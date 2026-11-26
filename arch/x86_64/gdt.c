/*
 * gdt.c — The kernel's own GDT and TSS.
 *
 * The loader's GDT lived in Stage 2's temporary memory, so the kernel sets up its own.
 * In long mode segment bases and limits are not used; the GDT's real job is the privilege
 * ring: descriptors for ring 0 (kernel) and ring 3 (user) code and data.
 *
 * TSS (Task State Segment): in long mode it is not used for task switching but for stack
 * addresses. If an interrupt arrives while ring 3 runs, the CPU switches to the stack in
 * TSS.rsp[0] (the user stack cannot be trusted). ist[0] is a separate stack for double
 * faults, so that even a fault caused by a stack overflow can still be reported.
 * Sources: Intel SDM vol. 3A, 3.4.5 and 8.7; OSDev "GDT", "Task State Segment".
 */
#include "arch.h"
#include "x86_64.h"

struct tss {
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

/* Descriptors: access byte 9A/92 = ring 0 code/data, FA/F2 = ring 3 code/data; flags
 * nibble A = 64-bit code (L=1), C = 32-bit data. User data comes before user code because
 * that is the order the syscall/sysret instructions expect. */
static uint64_t gdt[7] = {
    0,                          /* 0x00: null */
    0x00AF9A000000FFFF,         /* 0x08: kernel code */
    0x00CF92000000FFFF,         /* 0x10: kernel data */
    0x00CFF2000000FFFF,         /* 0x18: user data */
    0x00AFFA000000FFFF,         /* 0x20: user code */
    0, 0,                       /* 0x28: TSS (16 bytes, filled in below) */
};

static struct tss tss;
static uint8_t double_fault_stack[4096] __attribute__((aligned(16)));

#define TSS_TYPE_AVAILABLE 0x89 /* Present (P=1), 64-bit TSS */

void gdt_init(void)
{
    uint64_t base = (uint64_t)&tss, limit = sizeof(tss) - 1;
    tss.ist[0] = (uint64_t)double_fault_stack + sizeof(double_fault_stack);
    tss.iomap_base = sizeof(tss);       /* No I/O permission map: in/out forbidden in ring 3 */
    gdt[5] = (limit & 0xFFFF) | ((base & 0xFFFFFF) << 16) | ((uint64_t)TSS_TYPE_AVAILABLE << 40) |
             ((limit >> 16 & 0xF) << 48) | ((base >> 24 & 0xFF) << 56);
    gdt[6] = base >> 32;

    struct { uint16_t limit; uint64_t base; } __attribute__((packed))
        gdtr = { sizeof(gdt) - 1, (uint64_t)gdt };

    /* CS cannot be written directly: a far return (lretq) takes the new CS:RIP from the stack. */
    __asm__ volatile("lgdt %0\n\t"
                     "pushq %1\n\t"
                     "leaq 1f(%%rip), %%rax\n\t"
                     "pushq %%rax\n\t"
                     "lretq\n"
                     "1:\n\t"
                     "movw %2, %%ax\n\t"
                     "movw %%ax, %%ds\n\t"
                     "movw %%ax, %%es\n\t"
                     "movw %%ax, %%ss\n\t"
                     "xorw %%ax, %%ax\n\t"
                     "movw %%ax, %%fs\n\t"
                     "movw %%ax, %%gs\n\t"
                     "ltr %w3"
                     : : "m"(gdtr), "i"(KERNEL_CS), "i"(KERNEL_DS), "r"(TSS_SEL)
                     : "rax", "memory");
}

void arch_set_kernel_stack(uint64_t top)
{
    tss.rsp[0] = top;
}
