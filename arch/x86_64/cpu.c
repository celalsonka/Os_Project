/*
 * cpu.c — CPU start-up, the interrupt flag, and preparing task stacks.
 */
#include "arch.h"
#include "x86_64.h"

#define RFLAGS_IF (1 << 9)              /* Interrupts-enabled flag */

const char arch_name[] = "x86_64, BIOS";

void arch_init(void)
{
    gdt_init();
    idt_init();
    irq_init();
    keyboard_init();
}

void arch_enable_interrupts(void)
{
    __asm__ volatile("sti");
}

uint64_t arch_irq_save(void)
{
    uint64_t rflags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(rflags) : : "memory");
    return rflags;
}

void arch_irq_restore(uint64_t state)
{
    if (state & RFLAGS_IF)
        __asm__ volatile("sti" : : : "memory");
}

/* "sti; hlt" together: sti delays interrupts until the next instruction has finished, so
 * an interrupt cannot slip in between sti and hlt and be missed as a wake-up. */
void arch_wait_for_interrupt(void)
{
    __asm__ volatile("sti; hlt" : : : "memory");
}

/* PCI devices see the CPU's caches on the PC, so only the order matters: mfence finishes
 * every earlier load and store before any later one. */
void arch_dma_barrier(void)
{
    __asm__ volatile("mfence" : : : "memory");
}

/* A new task's stack is prepared with a frame that arch_context_switch "restores" the first
 * time: 6 zeroed registers and entry as the return address. The fake return address on top
 * gives entry the stack alignment the C calling convention expects (RSP % 16 == 8). */
uint64_t arch_stack_init(uint64_t stack_top, void (*entry)(void))
{
    uint64_t *sp = (uint64_t *)(stack_top & ~0xFULL);
    *--sp = 0;                          /* entry's "return address" (it never returns) */
    *--sp = (uint64_t)entry;            /* arch_context_switch's ret goes here */
    for (int i = 0; i < 6; i++)         /* rbp, rbx, r12, r13, r14, r15 */
        *--sp = 0;
    return (uint64_t)sp;
}
