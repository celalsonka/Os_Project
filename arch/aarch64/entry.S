/*
 * entry.S — The first kernel code that runs (aarch64, Raspberry Pi 4).
 *
 * The Pi firmware (start4.elf, the GPU's program) loads kernel8.img to 0x80000 and starts all
 * four CPU cores there in EL2. (QEMU's raspi4b does the same.) Exception levels are ARM's
 * privilege rings: EL0 = user programs, EL1 = kernel, EL2 = hypervisor, EL3 = secure monitor.
 * Our kernel belongs in EL1, so this code
 *   1. parks cores 1-3 (this OS uses one core),
 *   2. drops from EL2 to EL1 (an "exception return" to a lower level),
 *   3. clears .bss, sets up the stack and calls arch_boot (boot.c) in C, passing on x0: the
 *      firmware puts the address of the device tree (its description of the board) there.
 * The MMU stays off until arch_paging_init: all memory is then "device" memory, which allows
 * only aligned accesses (the Makefile passes -mstrict-align).
 * Sources: ARM ARM D1.11 (exception return), D13.2 (HCR_EL2, SCTLR_EL1, SPSR);
 * Raspberry Pi documentation "config.txt / Boot options" (kernel load address, EL2 start).
 */

#define MPIDR_CORE_MASK 0xFF            /* Aff0 = core number within the cluster */
#define CURRENT_EL_EL2  (2 << 2)        /* CurrentEL holds the level in bits 3:2 */
#define HCR_EL2_RW      (1 << 31)       /* EL1 runs in AArch64 (not 32-bit) state */
#define CNTHCTL_EL1_ACCESS 3            /* EL1PCTEN | EL1PCEN: EL1 may use the physical timer */
/* SCTLR_EL1: bits that must be 1 (RES1 in ARMv8.0: 29, 28, 23, 22, 20, 11), I = instruction
 * cache on (bit 12), SA = stack alignment check at EL1 (bit 3). MMU (M, bit 0) and data cache
 * (C, bit 2) stay off for now; SA0 (EL0 stack check, bit 4) stays off: see vectors.S. */
#define SCTLR_EL1_RES1  0x30D00800
#define SCTLR_EL1_I     (1 << 12)
#define SCTLR_EL1_SA    (1 << 3)
/* SPSR for the "return" to EL1: M = EL1h (EL1, using SP_EL1) and D, A, I, F masked
 * (debug, SError, IRQ and FIQ interrupts off). */
#define SPSR_EL1H_MASKED 0x3C5

.section .text.entry
.global _start
_start:
    mrs x1, mpidr_el1
    and x1, x1, #MPIDR_CORE_MASK
    cbnz x1, park                       // Cores 1-3

    ldr x1, =(SCTLR_EL1_RES1 | SCTLR_EL1_I | SCTLR_EL1_SA)
    msr sctlr_el1, x1
    mrs x1, CurrentEL
    cmp x1, #CURRENT_EL_EL2
    b.ne in_el1                         // Already in EL1 (no hypervisor level)

    ldr x1, =HCR_EL2_RW
    msr hcr_el2, x1
    mov x1, #CNTHCTL_EL1_ACCESS
    msr cnthctl_el2, x1
    msr cntvoff_el2, xzr                // Virtual counter = physical counter
    mov x1, #SPSR_EL1H_MASKED
    msr spsr_el2, x1
    adr x1, in_el1
    msr elr_el2, x1
    eret                                // "Return" to in_el1, now in EL1

in_el1:
    // .bss: global variables without an initial value; C assumes they are 0, but a flat
    // binary does not store .bss. The stack is inside .bss too: clear it before using it.
    ldr x1, =__bss_start
    ldr x2, =__bss_end
1:  cmp x1, x2
    b.hs 2f
    str xzr, [x1], #8                   // Store 0, then x1 += 8 (linker.ld aligns to 8)
    b 1b
2:  ldr x1, =stack_top
    mov sp, x1                          // 16-byte aligned: an AAPCS64 (calling convention) rule
    mov x29, #0                         // End of the frame chain (GDB backtraces stop here)
    bl arch_boot                        // arch_boot(x0 = device tree); never returns

park:                                   // Cores 1-3 sleep for good
    wfe                                 // "Wait for event": low-power sleep
    b park

/* arch_halt — Stops the CPU for good (kernel/include/arch.h). */
.text
.global arch_halt
arch_halt:
    msr daifset, #0xF                   // Mask all interrupts
1:  wfi
    b 1b

.bss
.balign 16
    .skip 16384                         // 16 KiB stack; grows downwards
stack_top:
