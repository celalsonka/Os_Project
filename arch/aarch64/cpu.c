/*
 * cpu.c — CPU start-up and the interrupt mask.
 *
 * PSTATE.DAIF holds four mask bits (Debug, SError, IRQ, FIQ); "msr daifset/daifclr, #2" sets or
 * clears only I, the IRQ mask: x86's cli/sti. The DAIF register shows I as bit 7.
 */
#include "arch.h"
#include "aarch64.h"

#define DAIF_I          (1 << 7)
#define DAIF_SET_I      2               /* Immediate for msr daifset/daifclr: the I bit */

void arch_init(void)
{
    exception_init();
    gic_init();
    timer_init();
}

void arch_enable_interrupts(void)
{
    __asm__ volatile("msr daifclr, %0" : : "i"(DAIF_SET_I) : "memory");
}

uint64_t arch_irq_save(void)
{
    uint64_t daif = read_sysreg(daif);
    __asm__ volatile("msr daifset, %0" : : "i"(DAIF_SET_I) : "memory");
    return daif;
}

void arch_irq_restore(uint64_t state)
{
    if (!(state & DAIF_I))
        arch_enable_interrupts();
}

/* "wfi" (wait for interrupt) also wakes up for an interrupt that is pending but masked, so
 * nothing can be missed between the two instructions; unmasking then delivers it. */
void arch_wait_for_interrupt(void)
{
    __asm__ volatile("wfi" : : : "memory");
    arch_enable_interrupts();
}
