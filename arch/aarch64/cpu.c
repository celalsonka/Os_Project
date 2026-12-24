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

/* "dsb sy": every earlier memory access has completed for every observer in the system, the
 * PCIe bus included, before any later one starts. (gcc's fences use "dmb ish", which orders
 * accesses only as the other cores see them.) */
void arch_dma_barrier(void)
{
    __asm__ volatile("dsb sy" : : : "memory");
}

/* Top of the current task's kernel stack: switch.S puts SP_EL1 here before entering EL0. */
uint64_t kernel_stack_top;

void arch_set_kernel_stack(uint64_t top)
{
    kernel_stack_top = top;
}

/* A new task's stack gets a frame that arch_context_switch "restores" the first time: x19-x29
 * zero and x30 (the return address) = entry, so its "ret" starts the task. */
uint64_t arch_stack_init(uint64_t stack_top, void (*entry)(void))
{
    uint64_t *sp = (uint64_t *)(stack_top & ~0xFULL);
    sp -= 12;                           /* x19-x30, as in switch.S */
    for (int i = 0; i < 11; i++)
        sp[i] = 0;
    sp[11] = (uint64_t)entry;           /* x30 */
    return (uint64_t)sp;
}
