/*
 * irq.c — Hardware interrupts: the 8259 PIC and the 8253/8254 PIT timer.
 *
 * The PIC (Programmable Interrupt Controller) forwards 16 interrupt lines from devices
 * (IRQ 0-15) to the CPU. At power-on it maps IRQ 0-7 to vectors 8-15, which clash with CPU
 * exceptions, so the IRQs are moved to vectors 32-47. After each interrupt the PIC must be
 * told "done" (EOI), or that line never interrupts again.
 * The PIT divides a 1193182 Hz clock to produce a regular interrupt (IRQ 0): the source of time.
 * Sources: OSDev "8259 PIC", "Programmable Interval Timer".
 */
#include "arch.h"
#include "x86_64.h"

#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1
#define PIC_EOI    0x20
#define PIC_READ_ISR 0x0B           /* OCW3: read the "in service" register */
#define ICW1_INIT  0x11             /* Initialise; an ICW4 will follow */
#define ICW4_8086  0x01

#define IRQ_TIMER    0
#define IRQ_KEYBOARD 1
#define IRQ_CASCADE  2              /* The second PIC is connected to the first one here */
#define IRQ_SPURIOUS_MASTER 7
#define IRQ_SPURIOUS_SLAVE  15

#define PIT_CHANNEL0 0x40
#define PIT_COMMAND  0x43
#define PIT_RATE_GENERATOR 0x34     /* Channel 0, low+high byte, mode 2 (periodic) */
#define PIT_BASE_HZ  1193182

void irq_init(void)
{
    /* Initialisation sequence: ICW1 start, ICW2 vector base, ICW3 wiring, ICW4 mode. */
    outb(PIC1_CMD, ICW1_INIT);
    io_wait();
    outb(PIC2_CMD, ICW1_INIT);
    io_wait();
    outb(PIC1_DATA, 32);            /* IRQ 0-7  -> vectors 32-39 */
    io_wait();
    outb(PIC2_DATA, 40);            /* IRQ 8-15 -> vectors 40-47 */
    io_wait();
    outb(PIC1_DATA, 1 << IRQ_CASCADE);
    io_wait();
    outb(PIC2_DATA, IRQ_CASCADE);
    io_wait();
    outb(PIC1_DATA, ICW4_8086);
    io_wait();
    outb(PIC2_DATA, ICW4_8086);
    io_wait();

    /* Masks: 1 = disabled. Only the timer and the keyboard are enabled. */
    outb(PIC1_DATA, (uint8_t)~((1 << IRQ_TIMER) | (1 << IRQ_KEYBOARD)));
    outb(PIC2_DATA, 0xFF);

    uint16_t divisor = PIT_BASE_HZ / TIMER_HZ;
    outb(PIT_COMMAND, PIT_RATE_GENERATOR);
    outb(PIT_CHANNEL0, divisor & 0xFF);
    outb(PIT_CHANNEL0, divisor >> 8);
}

/* Spurious interrupt: the PIC may report a withdrawn request as IRQ 7/15. The ISR register
 * shows whether it is really in service; if not, that PIC must not get an EOI. */
static bool is_spurious(int irq)
{
    if (irq == IRQ_SPURIOUS_MASTER) {
        outb(PIC1_CMD, PIC_READ_ISR);
        return !(inb(PIC1_CMD) & 0x80);
    }
    if (irq == IRQ_SPURIOUS_SLAVE) {
        outb(PIC2_CMD, PIC_READ_ISR);
        if (!(inb(PIC2_CMD) & 0x80)) {
            outb(PIC1_CMD, PIC_EOI);    /* The first PIC did forward it */
            return true;
        }
    }
    return false;
}

void irq_handle(int irq)
{
    if (is_spurious(irq))
        return;
    /* EOI first: the timer may switch to another task and not come back here for a while.
     * Interrupts stay disabled during the handler, so they cannot nest. */
    if (irq >= 8)
        outb(PIC2_CMD, PIC_EOI);
    outb(PIC1_CMD, PIC_EOI);

    if (irq == IRQ_TIMER)
        kernel_timer_tick();
    else if (irq == IRQ_KEYBOARD)
        keyboard_irq();
}
