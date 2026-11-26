/*
 * x86_64.h — x86_64 katmanının iç başlığı (yalnızca arch/x86_64/ içinden kullanılır).
 *
 * Port G/Ç ve özel yazmaç erişimi (in/out, MSR, CPUID, CR2/CR3) ile dosyalar arası
 * paylaşılan tanımlar: GDT seçicileri ve kesme anında yığında oluşan çerçeve.
 */
#ifndef ARCH_X86_64_H
#define ARCH_X86_64_H

#include <stdint.h>

/* GDT seçicileri (gdt.c'deki tablonun bayt ofsetleri). "| 3" istek ayrıcalığıdır (RPL):
 * kullanıcı (halka 3) seçicileri bu bitlerle kullanılır. */
#define KERNEL_CS 0x08
#define KERNEL_DS 0x10
#define USER_DS   (0x18 | 3)
#define USER_CS   (0x20 | 3)
#define TSS_SEL   0x28

/* Kesme çerçevesi: isr.asm'nin kaydettiği yazmaçlar + vektör/hata kodu + CPU'nun ittikleri.
 * Alan sırası isr.asm'deki push sırasının tersidir (yığın aşağı büyür). */
struct regs {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector, error;
    uint64_t rip, cs, rflags, rsp, ss;
};

void gdt_init(void);
void idt_init(void);
void irq_init(void);
void irq_handle(int irq);
void keyboard_init(void);
void keyboard_irq(void);

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/* Port 0x80 (kullanılmayan "POST kodu" portu) yazmak ~1 µs bekletir: eski cihazlara zaman tanır. */
static inline void io_wait(void)
{
    outb(0x80, 0);
}

static inline void cpu_relax(void)
{
    __asm__ volatile("pause");
}

/* MSR (Model Specific Register): işlemci özelliklerini açıp kapatan özel yazmaçlar. */
static inline uint64_t rdmsr(uint32_t msr)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static inline void wrmsr(uint32_t msr, uint64_t value)
{
    __asm__ volatile("wrmsr" : : "c"(msr), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)));
}

static inline uint32_t cpuid_edx(uint32_t leaf)
{
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(0));
    return d;
}

static inline uint64_t read_cr2(void)
{
    uint64_t v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}

static inline uint64_t read_cr3(void)
{
    uint64_t v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}

#endif
