/*
 * serial.c — The COM1 serial port (16550 UART), the kernel's basic debug output.
 *
 * QEMU connects the serial port to a file or a terminal, so the kernel's output can be
 * seen even when the screen does not work. Source: OSDev "Serial Ports".
 */
#include "arch.h"
#include "x86_64.h"

#define COM1            0x3F8
#define REG_DATA        0       /* Byte to send/received (DLAB=0) */
#define REG_INT_ENABLE  1       /* Interrupt enable (DLAB=0) */
#define REG_DIV_LOW     0       /* Baud divisor, low byte (DLAB=1) */
#define REG_DIV_HIGH    1       /* Baud divisor, high byte (DLAB=1) */
#define REG_FIFO        2
#define REG_LINE_CTRL   3
#define REG_MODEM_CTRL  4
#define REG_LINE_STATUS 5

#define LINE_DLAB       0x80    /* Switches registers 0/1 to the divisor */
#define LINE_8N1        0x03    /* 8 data bits, no parity, 1 stop bit */
#define STATUS_TX_EMPTY 0x20    /* Transmit buffer empty */
#define BAUD_DIVISOR    1       /* 115200 / 1 = 115200 baud */

void arch_serial_init(void)
{
    outb(COM1 + REG_INT_ENABLE, 0x00);          /* No interrupts: we poll */
    outb(COM1 + REG_LINE_CTRL, LINE_DLAB);
    outb(COM1 + REG_DIV_LOW, BAUD_DIVISOR);
    outb(COM1 + REG_DIV_HIGH, 0);
    outb(COM1 + REG_LINE_CTRL, LINE_8N1);       /* Also clears DLAB */
    outb(COM1 + REG_FIFO, 0xC7);                /* Enable and clear the FIFOs */
    outb(COM1 + REG_MODEM_CTRL, 0x03);          /* DTR + RTS: "ready" signals */
}

void arch_serial_putc(char c)
{
    while (!(inb(COM1 + REG_LINE_STATUS) & STATUS_TX_EMPTY))
        cpu_relax();
    outb(COM1 + REG_DATA, (uint8_t)c);
}
