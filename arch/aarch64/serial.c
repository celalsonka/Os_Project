/*
 * serial.c — The PL011 UART: the kernel's debug output and, on the Pi, also its keyboard.
 *
 * A UART sends and receives bytes one bit at a time over two wires (TX, RX). On the Pi 4 the
 * PL011 ("UART0") is brought out on GPIO 14 (TX, header pin 8) and GPIO 15 (RX, pin 10), with
 * ground on pin 6; a 3.3 V USB serial adapter connects them to a PC terminal (115200 8N1).
 * The firmware gives these pins to the simpler "mini UART" by default, so we switch them to
 * the PL011 ourselves (GPIO alternate function 0).
 * Received bytes raise an interrupt (serial_irq): they are the keyboard of this OS on the Pi.
 * Sources: ARM PrimeCell UART (PL011) Technical Reference Manual, chapter 3; BCM2711 ARM
 * Peripherals datasheet, chapters 5 (GPIO) and 11 (UART).
 */
#include "arch.h"
#include "aarch64.h"
#include "syscall.h"
#include "utf8.h"

#define UART0_BASE      (PERIPHERAL_BASE + 0x201000)
#define UART_DR         (UART0_BASE + 0x00)     /* Data register */
#define UART_FR         (UART0_BASE + 0x18)     /* Flag register */
#define UART_IBRD       (UART0_BASE + 0x24)     /* Integer baud rate divisor */
#define UART_FBRD       (UART0_BASE + 0x28)     /* Fractional baud rate divisor */
#define UART_LCRH       (UART0_BASE + 0x2C)     /* Line control */
#define UART_CR         (UART0_BASE + 0x30)     /* Control */
#define UART_IMSC       (UART0_BASE + 0x38)     /* Interrupt mask set/clear: 1 = enabled */
#define UART_ICR        (UART0_BASE + 0x44)     /* Interrupt clear */

#define FR_RXFE         (1 << 4)                /* Receive FIFO empty */
#define FR_TXFF         (1 << 5)                /* Transmit FIFO full */
#define LCRH_FEN        (1 << 4)                /* FIFOs on */
#define LCRH_WLEN_8     (3 << 5)                /* 8 data bits (no parity, 1 stop bit by default) */
#define CR_UARTEN       (1 << 0)
#define CR_TXE          (1 << 8)
#define CR_RXE          (1 << 9)
#define ICR_ALL         0x7FF
/* Receive interrupt: when the FIFO is half full (RX), or when bytes have waited a while (RT,
 * "receive timeout": a single typed key never fills the FIFO). */
#define INT_RX          (1 << 4)
#define INT_RT          (1 << 6)

/* What terminals send for Enter and Backspace, and what the kernel's tty expects. */
#define TERM_ENTER      '\r'
#define TERM_BACKSPACE  0x7F
#define TERM_ESC        0x1B

/* Baud rate divisor = UART clock / (16 * 115200). The firmware runs the UART clock at 48 MHz
 * (config.txt: init_uart_clock=48000000): 48e6 / 1843200 = 26.04 -> integer part 26,
 * fraction 0.04 * 64 = 3 (rounded). QEMU ignores the divisor. */
#define UART_IBRD_115200 26
#define UART_FBRD_115200 3

#define GPFSEL1         (GPIO_BASE + 0x04)      /* Function of GPIO 10-19, 3 bits each */
#define GPIO_PULL0      (GPIO_BASE + 0xE4)      /* Pull-up/down of GPIO 0-15, 2 bits each */
#define GPIO_TX         14
#define GPIO_RX         15
#define GPIO_FUNC_ALT0  4
#define GPIO_FUNC_MASK  7

/* Gives GPIO 14 and 15 to the PL011, with no pull resistors (the adapter drives the lines). */
static void route_pins(void)
{
    uint32_t sel = mmio_read(GPFSEL1);
    for (int pin = GPIO_TX; pin <= GPIO_RX; pin++) {
        int shift = (pin - 10) * 3;
        sel = (sel & ~(GPIO_FUNC_MASK << shift)) | (GPIO_FUNC_ALT0 << shift);
    }
    mmio_write(GPFSEL1, sel);
    mmio_write(GPIO_PULL0, mmio_read(GPIO_PULL0) & ~(0xFu << (GPIO_TX * 2)));
}

void arch_serial_init(void)
{
    mmio_write(UART_CR, 0);                     /* Off while it is being set up */
    route_pins();
    mmio_write(UART_ICR, ICR_ALL);
    mmio_write(UART_IBRD, UART_IBRD_115200);
    mmio_write(UART_FBRD, UART_FBRD_115200);
    mmio_write(UART_LCRH, LCRH_FEN | LCRH_WLEN_8);
    mmio_write(UART_CR, CR_UARTEN | CR_TXE | CR_RXE);
}

void arch_serial_putc(char c)
{
    while (mmio_read(UART_FR) & FR_TXFF)
        ;
    mmio_write(UART_DR, (uint8_t)c);
}

void serial_enable_irq(void)
{
    mmio_write(UART_IMSC, INT_RX | INT_RT);
}

/* Keys without a character arrive as an "escape sequence": Esc [ or Esc O, then numbers
 * separated by ';', then a final byte. Up = Esc[A, Delete = Esc[3~, Shift+Up = Esc[1;2A
 * (second number - 1: bit 0 = Shift, bit 2 = Ctrl). An Esc key press alone looks like the start
 * of one, so it is passed on only when the next byte shows that it was not (Esc Esc = Esc).
 * Source: xterm "Control Sequences", PC-Style Function Keys. */
static enum { NO_SEQUENCE, AFTER_ESC, IN_SEQUENCE } sequence;
static uint32_t numbers[2];
static int number_index;

static uint32_t sequence_key(uint8_t final)
{
    uint32_t key = 0;
    switch (final) {
    case 'A': key = KEY_NAV_UP; break;
    case 'B': key = KEY_NAV_DOWN; break;
    case 'C': key = KEY_NAV_RIGHT; break;
    case 'D': key = KEY_NAV_LEFT; break;
    case 'H': key = KEY_NAV_HOME; break;
    case 'F': key = KEY_NAV_END; break;
    case '~':
        switch (numbers[0]) {
        case 1: key = KEY_NAV_HOME; break;      /* PuTTY sends 1 and 4 for Home and End */
        case 3: key = KEY_NAV_DELETE; break;
        case 4: key = KEY_NAV_END; break;
        case 5: key = KEY_NAV_PAGE_UP; break;
        case 6: key = KEY_NAV_PAGE_DOWN; break;
        }
    }
    uint32_t mods = numbers[1] ? numbers[1] - 1 : 0;
    return key ? key | (mods & 1 ? KEY_WITH_SHIFT : 0) | (mods & 4 ? KEY_WITH_CTRL : 0) : 0;
}

/* Handles a byte that belongs to an escape sequence; false: it is an ordinary byte. */
static bool sequence_byte(uint8_t byte)
{
    if (sequence == IN_SEQUENCE) {
        if (byte >= '0' && byte <= '9') {
            numbers[number_index] = numbers[number_index] * 10 + (byte - '0');
        } else if (byte == ';') {
            number_index = 1;
        } else {
            sequence = NO_SEQUENCE;
            uint32_t key = sequence_key(byte);
            if (key)
                kernel_key_pressed(key);
        }
        return true;
    }
    if (sequence == AFTER_ESC) {
        sequence = NO_SEQUENCE;
        if (byte == '[' || byte == 'O') {
            sequence = IN_SEQUENCE;
            numbers[0] = numbers[1] = 0;
            number_index = 0;
            return true;
        }
        kernel_key_pressed(TERM_ESC);
        return byte == TERM_ESC;
    }
    if (byte == TERM_ESC)
        sequence = AFTER_ESC;
    return byte == TERM_ESC;
}

/* Empties the receive FIFO. A terminal sends text as UTF-8 (ğ = 2 bytes): the bytes are
 * assembled into code points and handed to the kernel like key presses (kernel/tty.c).
 * Ctrl+C arrives as byte 3, which is exactly the code tty expects. */
void serial_irq(void)
{
    static struct utf8_decoder decoder;
    while (!(mmio_read(UART_FR) & FR_RXFE)) {
        uint8_t byte = mmio_read(UART_DR) & 0xFF;      /* Bits 8-11 are error flags */
        uint32_t c;
        if (sequence_byte(byte))
            continue;
        if (byte == TERM_ENTER)
            kernel_key_pressed('\n');
        else if (byte == TERM_BACKSPACE)
            kernel_key_pressed('\b');
        else if (utf8_decode(&decoder, byte, &c))
            kernel_key_pressed(c);
    }
    mmio_write(UART_ICR, INT_RX | INT_RT);
}
