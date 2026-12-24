/*
 * loader.S — UART chain loader for the Raspberry Pi 4: receives the kernel over the serial
 * port and starts it, so a new kernel can be tried without moving the SD card.
 *
 * With "kernel=loader.img" in config.txt the firmware starts this program at 0x80000 instead
 * of the kernel. It
 *   1. copies itself to the address it is linked for (LOADER_ADDRESS in arch.mk, 32 MiB), out
 *      of the kernel's way, and continues there,
 *   2. says "loader: ready" on the UART and waits for a kernel (send-kernel.sh sends it):
 *        "BOOT"  size (4 bytes, little-endian)  the kernel image  checksum (4 bytes)
 *      checksum = the sum of all image bytes, modulo 2^32,
 *   3. stores the image at 0x80000, answers "loader: OK" (or an error, then waits again) and
 *      jumps to it, in the state the firmware left: EL2, MMU off, x0 = the address of the
 *      device tree (the firmware's description of the board).
 * Written in assembly so that it needs nothing from the kernel; the UART set-up is the same as
 * in serial.c. The kernel itself is unchanged: it cannot tell who loaded it.
 * Sources: as serial.c (PL011 TRM, BCM2711 datasheet); ARM ARM C6 (A64 instructions).
 */

#define KERNEL_ADDRESS  0x80000         // Where the firmware (and we) put the kernel
#define MPIDR_CORE_MASK 0xFF

#define UART0_BASE      0xFE201000      // As in serial.c
#define UART_DR         0x00
#define UART_FR         0x18
#define UART_IBRD       0x24
#define UART_FBRD       0x28
#define UART_LCRH       0x2C
#define UART_CR         0x30
#define FR_BUSY         (1 << 3)        // Still sending
#define FR_RXFE         (1 << 4)
#define FR_TXFF         (1 << 5)
#define LCRH_8N1_FIFO   0x70            // 8 data bits (WLEN = 3 << 5), FIFOs on (1 << 4)
#define CR_ENABLE       0x301           // UARTEN | TXE | RXE
#define IBRD_115200     26              // 48 MHz UART clock, see serial.c
#define FBRD_115200     3
#define GPFSEL1         0xFE200004
#define GPIO_PULL0      0xFE2000E4
#define GPFSEL1_14_15_MASK  (0x3F << 12)        // 3 bits for GPIO 14 and 15 each
#define GPFSEL1_14_15_ALT0  (0x24 << 12)        // Function 4 (alt 0) for both
#define PULL_14_15_MASK     (0xF << 28)

.section .text
.global _start
_start:
    mov x25, x0                         // The device tree address, for the kernel (step 3)
    mrs x0, mpidr_el1
    and x0, x0, #MPIDR_CORE_MASK
    cbnz x0, park

    // 1. Copy the whole loader to the address it was linked for. adr gives where this code
    //    is now (PC-relative), ldr = the linked address: the code up to "br" works anywhere.
    adr x1, _start
    ldr x2, =_start
    ldr x3, =loader_end
1:  ldr x4, [x1], #8
    str x4, [x2], #8
    cmp x2, x3
    b.lo 1b
    ic iallu                            // Instruction cache: forget the old contents there
    dsb sy
    isb
    ldr x0, =relocated
    br x0

relocated:
    ldr x0, =stack_top
    mov sp, x0
    bl uart_init

wait:
    adr x0, msg_ready
    bl print
    // 2. Wait for the magic word "BOOT", one byte at a time
    adr x19, magic
    mov x20, #0                         // Bytes of "BOOT" matched so far
2:  bl getc
    ldrb w1, [x19, x20]
    cmp w0, w1
    b.ne 3f
    add x20, x20, #1
    cmp x20, #4
    b.ne 2b
    b 4f
3:  mov x20, #0                         // Mismatch: start over (this byte may begin "BOOT")
    ldrb w1, [x19]
    cmp w0, w1
    b.ne 2b
    mov x20, #1
    b 2b

4:  bl get32
    mov w21, w0                         // w21 = size
    ldr x22, =KERNEL_ADDRESS            // x22 = where the next byte goes
    mov w23, #0                         // w23 = checksum
    mov w24, w21                        // w24 = bytes left
5:  cbz w24, 6f
    bl getc
    strb w0, [x22], #1
    add w23, w23, w0
    sub w24, w24, #1
    b 5b
6:  bl get32
    cmp w0, w23
    b.eq 7f
    adr x0, msg_bad
    bl print
    b wait

    // 3. Start the kernel
7:  adr x0, msg_ok
    bl print
8:  ldr w1, [x10, #UART_FR]             // Let the UART finish sending before the kernel resets it
    tst w1, #FR_BUSY
    b.ne 8b
    ic iallu                            // The kernel's code went through the data path
    dsb sy
    isb
    mov x0, x25
    ldr x1, =KERNEL_ADDRESS
    br x1

park:
    wfe
    b park

// uart_init — PL011 on GPIO 14/15 at 115200 8N1, as arch_serial_init in serial.c.
//   Out: x10 = UART0_BASE (kept by all routines below). Clobbers: x0-x2
uart_init:
    ldr x10, =UART0_BASE
    str wzr, [x10, #UART_CR]
    ldr x0, =GPFSEL1
    ldr w1, [x0]
    and w1, w1, #~GPFSEL1_14_15_MASK
    ldr w2, =GPFSEL1_14_15_ALT0         // (not encodable as an "orr" immediate)
    orr w1, w1, w2
    str w1, [x0]
    ldr x0, =GPIO_PULL0
    ldr w1, [x0]
    and w1, w1, #~PULL_14_15_MASK
    str w1, [x0]
    mov w0, #IBRD_115200
    str w0, [x10, #UART_IBRD]
    mov w0, #FBRD_115200
    str w0, [x10, #UART_FBRD]
    mov w0, #LCRH_8N1_FIFO
    str w0, [x10, #UART_LCRH]
    mov w0, #CR_ENABLE
    str w0, [x10, #UART_CR]
    ret

// getc — Waits for one received byte.  Out: w0 = the byte. Clobbers: w1
getc:
    ldr w1, [x10, #UART_FR]
    tst w1, #FR_RXFE
    b.ne getc
    ldr w0, [x10, #UART_DR]
    and w0, w0, #0xFF                   // Bits 8-11 are error flags
    ret

// get32 — Receives a 4-byte little-endian number.  Out: w0. Clobbers: w1-w3, x30 (saved)
get32:
    mov x3, x30
    mov w2, #0
    bl getc
    orr w2, w2, w0
    bl getc
    orr w2, w2, w0, lsl #8
    bl getc
    orr w2, w2, w0, lsl #16
    bl getc
    orr w2, w2, w0, lsl #24
    mov w0, w2
    mov x30, x3
    ret

// print — Sends the zero-terminated text at x0.  Clobbers: x0, w1, w2
print:
    ldrb w2, [x0], #1
    cbz w2, 2f
1:  ldr w1, [x10, #UART_FR]
    tst w1, #FR_TXFF
    b.ne 1b
    str w2, [x10, #UART_DR]
    b print
2:  ret

magic:      .ascii "BOOT"
msg_ready:  .asciz "loader: ready, waiting for a kernel (send-kernel.sh)\r\n"
msg_ok:     .asciz "loader: OK, starting the kernel\r\n"
msg_bad:    .asciz "loader: checksum error\r\n"

.ltorg                                  // The constants of the "ldr x, =value" instructions
.balign 16
    .skip 4096                          // Stack (only a few calls deep)
stack_top:
.balign 8
loader_end:
