/*
 * exception.c — Handling exceptions: reporting faults, system calls, dispatching interrupts.
 *
 * The counterpart of x86's idt.c. Every exception arrives here from vectors.S with a "kind"
 * (kernel or user, synchronous or interrupt). For a synchronous exception, ESR_EL1 (Exception
 * Syndrome Register) says what happened: its top 6 bits are the Exception Class (EC), e.g.
 * "svc instruction" or "data abort" (a failed memory access, x86's page fault); FAR_EL1 holds
 * the address that could not be accessed.
 * Sources: ARM ARM D1.10 and the ESR_EL1 / FAR_EL1 register descriptions (D17.2).
 */
#include "arch.h"
#include "aarch64.h"
#include "kprintf.h"
#include "panic.h"

enum kind { KERNEL_SYNC, KERNEL_IRQ, USER_SYNC, USER_IRQ, UNEXPECTED };    /* = vectors.S */

#define ESR_EC_SHIFT        26
#define ESR_EC_MASK         0x3F
#define EC_SVC64            0x15        /* "svc" in 64-bit state: a system call */
#define EC_INSTR_ABORT_LOW  0x20        /* Instruction fetch failed, from EL0 */
#define EC_DATA_ABORT_LOW   0x24        /* Data access failed, from EL0 */
#define EC_DATA_ABORT_SAME  0x25        /* Data access failed, in the kernel */

extern char exception_vectors[];        /* vectors.S */

void exception_init(void)
{
    write_sysreg(vbar_el1, exception_vectors);
    __asm__ volatile("isb");            /* Instruction barrier: later code sees the new VBAR */
}

static const char *ec_name(uint32_t ec)
{
    switch (ec) {
    case 0x00: return "Unknown instruction";
    case 0x07: return "FP/SIMD instruction";    /* Disabled: see -mgeneral-regs-only */
    case 0x0E: return "Illegal execution state";
    case EC_SVC64: return "System call";
    case EC_INSTR_ABORT_LOW: case 0x21: return "Instruction abort";
    case 0x22: return "PC alignment fault";
    case EC_DATA_ABORT_LOW: case EC_DATA_ABORT_SAME: return "Data abort";
    case 0x26: return "SP alignment fault";
    case 0x3C: return "Breakpoint (brk)";
    default: return "Exception";
    }
}

static void dump_registers(const struct regs *r)
{
    for (int i = 0; i < 31; i++)
        kprintf("X%-2d=%016lx%s", i, r->x[i], i % 4 == 3 || i == 30 ? "\n" : " ");
    kprintf("SP_EL0=%016lx ELR=%016lx SPSR=%016lx\n", r->sp_el0, r->elr, r->spsr);
}

/* The x86 messages "Program fault: #PF Page fault, ..." and "EXCEPTION: ..." have the same
 * shape here, so the tests and the reader see the same thing on both machines. */
static void handle_fault(struct regs *r, bool from_user)
{
    uint64_t esr = read_sysreg(esr_el1);
    uint32_t ec = (esr >> ESR_EC_SHIFT) & ESR_EC_MASK;
    kprintf("\n%s: %s, ESR 0x%lx, PC 0x%lx, address 0x%lx\n", from_user ? "Program fault" : "EXCEPTION",
            ec_name(ec), esr, r->elr, read_sysreg(far_el1));
    if (from_user)                      /* The program is at fault: end only that program */
        kernel_user_fault();
    dump_registers(r);
    panic("CPU exception in the kernel");
}

void exception_dispatch(struct regs *r, enum kind kind);    /* Called from vectors.S */

void exception_dispatch(struct regs *r, enum kind kind)
{
    switch (kind) {
    case KERNEL_IRQ:
    case USER_IRQ:
        irq_handle();
        break;
    case USER_SYNC:
        /* System call: number in x8, arguments in x0-x3, result in x0 (as on Linux) */
        if (((read_sysreg(esr_el1) >> ESR_EC_SHIFT) & ESR_EC_MASK) == EC_SVC64)
            r->x[0] = kernel_syscall(r->x[8], r->x[0], r->x[1], r->x[2], r->x[3]);
        else
            handle_fault(r, true);
        break;
    case KERNEL_SYNC:
        handle_fault(r, false);
        break;
    default:
        kprintf("\nUnexpected exception (FIQ/SError or a wrong mode)\n");
        handle_fault(r, false);
    }
}
