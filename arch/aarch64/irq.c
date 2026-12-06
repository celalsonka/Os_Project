/*
 * irq.c — Hardware interrupts: the GIC-400 interrupt controller and the ARM generic timer.
 *
 * The counterpart of x86's irq.c (PIC + PIT). The GIC (Generic Interrupt Controller) collects
 * the interrupt lines of all devices and forwards them to the CPU as one "IRQ" exception.
 * The CPU asks the GIC which line it was (reading the IAR register "acknowledges" it) and
 * says "done" by writing the same number to EOIR (End Of Interrupt), like the PIC's EOI.
 * Interrupt numbers (INTIDs): 16-31 are private to each core (PPIs, e.g. its timer), 32 and
 * up are shared device lines (SPIs). The GIC has two parts: the distributor (enables and
 * routes the lines) and the CPU interface (IAR/EOIR, priority mask).
 * The generic timer is built into every ARM core: a counter running at CNTFRQ_EL0 Hz and a
 * compare register; it fires when the counter has advanced by the value written to TVAL.
 * Sources: ARM GIC architecture specification v2 (chapters 3, 4); ARM ARM D11 (Generic
 * Timer); BCM2711 ARM Peripherals datasheet, chapter 6 (GIC-400 at 0xFF840000, interrupt map).
 */
#include "arch.h"
#include "aarch64.h"

#define GICD_BASE        0xFF841000ULL  /* Distributor */
#define GICC_BASE        0xFF842000ULL  /* CPU interface */
#define GICD_CTLR        (GICD_BASE + 0x000)
#define GICD_TYPER       (GICD_BASE + 0x004)
#define GICD_ISENABLER   (GICD_BASE + 0x100)    /* Set-enable, 1 bit per INTID */
#define GICD_ICENABLER   (GICD_BASE + 0x180)    /* Clear-enable */
#define GICD_IPRIORITYR  (GICD_BASE + 0x400)    /* Priority, 1 byte per INTID */
#define GICD_ITARGETSR   (GICD_BASE + 0x800)    /* Target cores, 1 byte per INTID (bit n = core n) */
#define GICC_CTLR        (GICC_BASE + 0x000)
#define GICC_PMR         (GICC_BASE + 0x004)    /* Priority mask: only higher priorities pass */
#define GICC_IAR         (GICC_BASE + 0x00C)    /* Interrupt acknowledge */
#define GICC_EOIR        (GICC_BASE + 0x010)    /* End of interrupt */

#define GIC_ENABLE       1
#define GIC_LINES_MASK   0x1F           /* GICD_TYPER.ITLinesNumber: (n + 1) * 32 INTIDs */
#define GIC_PRIORITY     0xA0           /* The same for all: interrupts do not nest */
#define GIC_PRIORITY_ALL 0xFF           /* Mask that lets every priority through */
#define GIC_CORE0        0x01
#define GIC_FIRST_SPI    32
#define GIC_SPURIOUS     1020           /* INTIDs 1020-1023: no interrupt after all */
#define INTID_MASK       0x3FF

#define INTID_VTIMER     27             /* PPI: this core's virtual timer (Cortex-A72 TRM) */
/* The PL011 is VideoCore interrupt 57; BCM2711 maps VideoCore interrupt n to INTID 96 + n. */
#define INTID_UART0      (96 + 57)

#define TIMER_ENABLE     1              /* CNTV_CTL_EL0: ENABLE=1, IMASK=0 (interrupt on) */

static uint64_t timer_interval;         /* Counter ticks per 1/TIMER_HZ second */

static void gic_enable(uint32_t id)
{
    mmio_write(GICD_ISENABLER + id / 32 * 4, 1u << (id % 32));
}

void gic_init(void)
{
    uint32_t lines = ((mmio_read(GICD_TYPER) & GIC_LINES_MASK) + 1) * 32;
    mmio_write(GICD_CTLR, 0);
    for (uint32_t id = 0; id < lines; id += 32)
        mmio_write(GICD_ICENABLER + id / 32 * 4, 0xFFFFFFFF);  /* All off */
    for (uint32_t id = 0; id < lines; id++) {
        *(volatile uint8_t *)(GICD_IPRIORITYR + id) = GIC_PRIORITY;
        if (id >= GIC_FIRST_SPI)        /* (PPI targets are read-only: always this core) */
            *(volatile uint8_t *)(GICD_ITARGETSR + id) = GIC_CORE0;
    }
    mmio_write(GICD_CTLR, GIC_ENABLE);
    mmio_write(GICC_PMR, GIC_PRIORITY_ALL);
    mmio_write(GICC_CTLR, GIC_ENABLE);

    gic_enable(INTID_UART0);
    serial_enable_irq();
}

static void timer_reload(void)
{
    write_sysreg(cntv_tval_el0, timer_interval);
}

void timer_init(void)
{
    timer_interval = read_sysreg(cntfrq_el0) / TIMER_HZ;   /* The firmware sets the frequency */
    timer_reload();
    write_sysreg(cntv_ctl_el0, TIMER_ENABLE);
    gic_enable(INTID_VTIMER);
}

/* Like x86's PIC, the GIC gets its EOI before the handler runs: the timer may switch to
 * another task, and so may the UART (Ctrl+C stops the running program), and neither comes
 * back here for a while. Without the EOI that line would stay silent until then.
 * The timer gets its new deadline first, or its still-active line would fire again at once.
 * The UART's line stays active until serial_irq has emptied its buffer; interrupts are masked
 * meanwhile, and if a task switch interrupts the emptying, the line fires again later. */
void irq_handle(void)
{
    uint32_t iar = mmio_read(GICC_IAR);
    uint32_t id = iar & INTID_MASK;
    if (id >= GIC_SPURIOUS)
        return;
    if (id == INTID_VTIMER)
        timer_reload();
    mmio_write(GICC_EOIR, iar);
    if (id == INTID_VTIMER)
        kernel_timer_tick();
    else if (id == INTID_UART0)
        serial_irq();
}
