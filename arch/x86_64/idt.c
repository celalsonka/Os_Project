/*
 * idt.c — IDT (Interrupt Descriptor Table) ve kesme dağıtıcısı.
 *
 * IDT, 256 kesme vektörünün her biri için "bu kesme gelince nereye atlanacak" bilgisini
 * tutar. Vektör 0-31 işlemci istisnaları (sıfıra bölme, sayfa hatası...), 32-47 PIC'ten
 * gelen donanım kesmeleri (irq.c), 0x80 sistem çağrısıdır. Hepsi isr.asm'deki ortak
 * koddan interrupt_dispatch'e gelir.
 * Kaynak: Intel SDM Cilt 3A, Bölüm 6; OSDev "Interrupt Descriptor Table", "Exceptions".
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

#define GATE_INTERRUPT 0x8E     /* P=1, DPL=0, tür 0xE: kesme kapısı (girişte IF=0 olur) */
#define GATE_DPL3      0x60     /* Halka 3'teki "int" komutu bu kapıyı çağırabilir */

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;          /* Atlanacak kod segmenti: 64-bit çekirdek kodu */
    uint8_t ist;                /* 0 değilse TSS.ist[n-1] yığınına geç */
    uint8_t flags;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

static struct idt_entry idt[256];
extern const uint64_t isr_table[256];

static const char *const exception_names[32] = {
    "#DE Sifira bolme", "#DB Hata ayiklama", "NMI", "#BP Kesme noktasi", "#OF Tasma",
    "#BR Sinir asimi", "#UD Gecersiz komut", "#NM FPU yok", "#DF Cift hata", 0,
    "#TS Gecersiz TSS", "#NP Segment yok", "#SS Yigin hatasi", "#GP Genel koruma hatasi",
    "#PF Sayfa hatasi", 0, "#MF x87 hatasi", "#AC Hizalama hatasi", "#MC Makine denetimi",
    "#XM SIMD hatasi", "#VE Sanallastirma", "#CP Denetim akisi",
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
    const char *name = exception_names[r->vector] ? exception_names[r->vector] : "Ayrilmis istisna";
    bool from_user = (r->cs & 3) == 3;  /* Kesilen kodun halkası, CS'nin alt iki bitinde */

    kprintf("\n%s: %s, hata kodu 0x%lx, RIP 0x%lx", from_user ? "Program hatasi" : "ISTISNA",
            name, r->error, r->rip);
    if (r->vector == VECTOR_PAGE_FAULT)  /* CR2 = erişilmeye çalışılan adres */
        kprintf(", adres 0x%lx", read_cr2());
    kprintf("\n");

    if (from_user)                      /* Hatalı olan program: yalnızca onu sonlandır */
        kernel_user_fault();
    dump_registers(r);
    panic("cekirdekte islemci istisnasi");
}

void interrupt_dispatch(struct regs *r);    /* isr.asm çağırır */

void interrupt_dispatch(struct regs *r)
{
    if (r->vector < VECTOR_IRQ_FIRST)
        handle_exception(r);
    else if (r->vector <= VECTOR_IRQ_LAST)
        irq_handle((int)(r->vector - VECTOR_IRQ_FIRST));
    else if (r->vector == VECTOR_SYSCALL)   /* Numara RAX'ta, argümanlar RDI/RSI/RDX'te, sonuç RAX'a */
        r->rax = kernel_syscall(r->rax, r->rdi, r->rsi, r->rdx);
}
