/*
 * idt.c — The IDT (Interrupt Descriptor Table) and the interrupt dispatcher.
 *
 * For each of the 256 interrupt vectors the IDT says where to jump when it arrives.
 * Vectors 0-31 are CPU exceptions (divide by zero, page fault ...), 32-47 hardware
 * interrupts from the PIC (irq.c), 0x80 the system call. All of them reach
 * interrupt_dispatch through the common code in isr.asm.
 * Sources: Intel SDM vol. 3A, chapter 6; OSDev "Interrupt Descriptor Table", "Exceptions".
 */
#include "arch.h"
#include "kprintf.h"
#include "panic.h"
#include "x86_64.h"

#define VECTOR_DOUBLE_FAULT 8
#define VECTOR_PAGE_FAULT   14
#define VECTOR_IRQ_FIRST    32
#define VECTOR_IRQ_LAST     47
#define VECTOR_SYSCALL      0x80

#define GATE_INTERRUPT 0x8E     /* P=1, DPL=0, type 0xE: interrupt gate (IF is cleared on entry) */
#define GATE_DPL3      0x60     /* The "int" instruction in ring 3 may use this gate */

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;          /* Code segment to jump to: 64-bit kernel code */
    uint8_t ist;                /* If not 0, switch to the stack TSS.ist[n-1] */
    uint8_t flags;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

static struct idt_entry idt[256];
extern const uint64_t isr_table[256];

static const char *const exception_names[32] = {
    "#DE Divide error", "#DB Debug", "NMI", "#BP Breakpoint", "#OF Overflow",
    "#BR Bound range exceeded", "#UD Invalid opcode", "#NM No FPU", "#DF Double fault", 0,
    "#TS Invalid TSS", "#NP Segment not present", "#SS Stack fault", "#GP General protection",
    "#PF Page fault", 0, "#MF x87 error", "#AC Alignment check", "#MC Machine check",
    "#XM SIMD error", "#VE Virtualization", "#CP Control protection",
};

void idt_init(void)
{
    for (int v = 0; v < 256; v++) {
        uint64_t addr = isr_table[v];
        idt[v] = (struct idt_entry){
            .offset_low = addr & 0xFFFF,
            .selector = KERNEL_CS,
            .flags = GATE_INTERRUPT,
            .offset_mid = (addr >> 16) & 0xFFFF,
            .offset_high = addr >> 32,
        };
    }
    idt[VECTOR_DOUBLE_FAULT].ist = 1;
    idt[VECTOR_SYSCALL].flags |= GATE_DPL3;

    struct { uint16_t limit; uint64_t base; } __attribute__((packed))
        idtr = { sizeof(idt) - 1, (uint64_t)idt };
    __asm__ volatile("lidt %0" : : "m"(idtr));
}

static void dump_registers(const struct regs *r)
{
    kprintf("RIP=%016lx RSP=%016lx RFLAGS=%016lx CS=%lx\n", r->rip, r->rsp, r->rflags, r->cs);
    kprintf("RAX=%016lx RBX=%016lx RCX=%016lx RDX=%016lx\n", r->rax, r->rbx, r->rcx, r->rdx);
    kprintf("RSI=%016lx RDI=%016lx RBP=%016lx R8 =%016lx\n", r->rsi, r->rdi, r->rbp, r->r8);
    kprintf("R9 =%016lx R10=%016lx R11=%016lx R12=%016lx\n", r->r9, r->r10, r->r11, r->r12);
    kprintf("R13=%016lx R14=%016lx R15=%016lx CR3=%016lx\n", r->r13, r->r14, r->r15, read_cr3());
}

static void handle_exception(struct regs *r)
{
    const char *name = exception_names[r->vector] ? exception_names[r->vector] : "Reserved exception";
    bool from_user = (r->cs & 3) == 3;  /* The ring of the interrupted code: low two bits of CS */

    kprintf("\n%s: %s, error code 0x%lx, RIP 0x%lx", from_user ? "Program fault" : "EXCEPTION",
            name, r->error, r->rip);
    if (r->vector == VECTOR_PAGE_FAULT)  /* CR2 = the address that was accessed */
        kprintf(", address 0x%lx", read_cr2());
    kprintf("\n");

    if (from_user)                      /* The program is at fault: end only that program */
        kernel_user_fault();
    dump_registers(r);
    panic("CPU exception in the kernel");
}

void interrupt_dispatch(struct regs *r);    /* Called from isr.asm */

void interrupt_dispatch(struct regs *r)
{
    if (r->vector < VECTOR_IRQ_FIRST)
        handle_exception(r);
    else if (r->vector <= VECTOR_IRQ_LAST)
        irq_handle((int)(r->vector - VECTOR_IRQ_FIRST));
    else if (r->vector == VECTOR_SYSCALL)   /* Number in RAX, arguments in RDI/RSI/RDX/R10 (as on Linux), result in RAX */
        r->rax = kernel_syscall(r->rax, r->rdi, r->rsi, r->rdx, r->r10);
}
