/*
 * switch.S — Task switching and entering user mode (aarch64).
 */

#define SWITCH_FRAME    (12 * 8)        // x19-x30: the callee-saved registers + return address
#define SPSR_EL0T       0               // EL0, its own stack pointer (SP_EL0), interrupts unmasked

.text

/* arch_context_switch(uint64_t *save_sp, uint64_t new_sp)
 * In: x0 = where to save this task's stack pointer, x1 = the new task's stack pointer.
 * The AAPCS64 calling convention lets a function change x0-x18 freely: the caller has
 * already saved what it needs. So only x19-x29, the return address (x30) and SP make up a
 * task's state here, as on x86 (rbx, rbp, r12-r15, RSP). Source: xv6 swtch.S. */
.global arch_context_switch
arch_context_switch:
    sub sp, sp, #SWITCH_FRAME
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    mov x2, sp
    str x2, [x0]
    mov sp, x1
    ldp x19, x20, [sp, #0]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    add sp, sp, #SWITCH_FRAME
    ret                                 // To x30: where the new task left off

/* arch_enter_user(uint64_t entry, uint64_t user_stack, uint64_t arg) — never returns.
 * In: x0 = program entry, x1 = its stack, x2 = the argument for the program (in x0).
 * EL0 is entered "as if returning from an exception": eret jumps to ELR_EL1 at the level
 * in SPSR_EL1. Our own stack pointer is reset to the top of this task's kernel stack: SP_EL1
 * keeps that value while the program runs, so its exceptions land on an empty kernel stack
 * (x86 takes it from TSS.rsp0). Registers are cleared so no kernel values leak. */
.global arch_enter_user
arch_enter_user:
    and x1, x1, #~15                    // AAPCS64: the stack pointer is 16-byte aligned
    msr sp_el0, x1
    msr elr_el1, x0
    mov x3, #SPSR_EL0T
    msr spsr_el1, x3
    adrp x3, kernel_stack_top
    ldr x3, [x3, :lo12:kernel_stack_top]
    mov sp, x3
    mov x0, x2
    mov x1, #0
    mov x2, #0
    mov x3, #0
    mov x4, #0
    mov x5, #0
    mov x6, #0
    mov x7, #0
    mov x8, #0
    mov x9, #0
    mov x10, #0
    mov x11, #0
    mov x12, #0
    mov x13, #0
    mov x14, #0
    mov x15, #0
    mov x16, #0
    mov x17, #0
    mov x18, #0
    mov x19, #0
    mov x20, #0
    mov x21, #0
    mov x22, #0
    mov x23, #0
    mov x24, #0
    mov x25, #0
    mov x26, #0
    mov x27, #0
    mov x28, #0
    mov x29, #0
    mov x30, #0
    eret
