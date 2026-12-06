/*
 * vectors.S — The exception vector table: where the CPU jumps on an interrupt or exception.
 *
 * x86 has a table of 256 gate descriptors (the IDT); aarch64 has one table of code, whose
 * address is in VBAR_EL1. It has 16 slots of 0x80 bytes (32 instructions): 4 kinds
 * (synchronous = an exception caused by an instruction, e.g. a fault or "svc"; IRQ; FIQ;
 * SError) x 4 origins (EL1 using SP_EL0, EL1 using SP_EL1, EL0 in 64-bit, EL0 in 32-bit).
 * On entry the CPU saves the return address in ELR_EL1 and the processor state in SPSR_EL1,
 * masks interrupts, switches to EL1 and to its own stack pointer SP_EL1. When the exception
 * comes from EL0 that is the current task's kernel stack (see arch_enter_user in switch.S).
 * Every slot saves all registers in a struct regs frame (aarch64.h) and calls
 * exception_dispatch(frame, kind) in C; "eret" then returns to the interrupted code.
 * Sources: ARM ARM D1.10 (exception vectors), D1.11 (exception return).
 */

#define FRAME_SIZE      (34 * 8)        // struct regs: x0-x30, sp_el0, elr, spsr (16-byte multiple)

// The kinds passed to exception_dispatch (exception.c)
#define KERNEL_SYNC     0
#define KERNEL_IRQ      1
#define USER_SYNC       2
#define USER_IRQ        3
#define UNEXPECTED      4

// One slot: make room for the frame, save x0/x1, x1 = kind, continue in common code.
.macro slot kind
.balign 0x80
    sub sp, sp, #FRAME_SIZE
    stp x0, x1, [sp, #0]
    mov x1, #\kind
    b exception_common
.endm

.text
.balign 0x800                           // VBAR_EL1 needs a 2 KiB aligned address
.global exception_vectors
exception_vectors:
    slot UNEXPECTED                     // EL1 with SP_EL0: we never run like that
    slot UNEXPECTED
    slot UNEXPECTED
    slot UNEXPECTED
    slot KERNEL_SYNC                    // EL1 with SP_EL1: the kernel itself
    slot KERNEL_IRQ
    slot UNEXPECTED                     // FIQ: not used
    slot UNEXPECTED                     // SError: asynchronous memory system error
    slot USER_SYNC                      // EL0, 64-bit: user programs
    slot USER_IRQ
    slot UNEXPECTED
    slot UNEXPECTED
    slot UNEXPECTED                     // EL0, 32-bit: we have no 32-bit programs
    slot UNEXPECTED
    slot UNEXPECTED
    slot UNEXPECTED

// In: x1 = kind; x0/x1 already saved at the bottom of the frame.
exception_common:
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    // The user stack pointer, return address and state belong to the interrupted code: if
    // the handler switches tasks, another task overwrites these registers before we return.
    mrs x2, sp_el0
    stp x30, x2, [sp, #240]
    mrs x2, elr_el1
    mrs x3, spsr_el1
    stp x2, x3, [sp, #256]

    mov x0, sp                          // struct regs *
    bl exception_dispatch

    ldp x2, x3, [sp, #256]
    msr elr_el1, x2
    msr spsr_el1, x3
    ldp x30, x2, [sp, #240]
    msr sp_el0, x2
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    add sp, sp, #FRAME_SIZE
    eret                                // Back to ELR_EL1, with SPSR_EL1's level and interrupt mask
