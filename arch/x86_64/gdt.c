/*
 * gdt.c — Çekirdeğin kendi GDT'si ve TSS'si.
 *
 * Bootloader'ın GDT'si Stage 2'nin geçici belleğindeydi; kernel kendininkini kurar.
 * Long mode'da segmentlerin taban/sınırı kullanılmaz, GDT'nin asıl işi ayrıcalık halkası
 * vermektir: halka 0 (çekirdek) ve halka 3 (kullanıcı) kod/veri tanımlayıcıları.
 *
 * TSS (Task State Segment): long mode'da görev değiştirmek için değil, yığın adresleri
 * için var. Halka 3'te çalışırken kesme gelirse CPU yığını TSS.rsp[0]'a geçirir
 * (kullanıcı yığınına güvenilemez). ist[0] ise çift hata için ayrı bir yığındır:
 * yığın taşması yüzünden oluşan bir hatayı bile raporlayabilmek için.
 * Kaynak: Intel SDM Cilt 3A, 3.4.5 ve 8.7; OSDev "GDT", "Task State Segment".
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

/* Tanımlayıcılar: erişim baytı 9A/92 = halka 0 kod/veri, FA/F2 = halka 3 kod/veri;
 * bayrak dörtlüsü A = 64-bit kod (L=1), C = 32-bit veri. Kullanıcı verisinin koddan
 * önce gelmesi ileride syscall/sysret komutlarının beklediği sıradır. */
static uint64_t gdt[7] = {
    0,                          /* 0x00: boş */
    0x00AF9A000000FFFF,         /* 0x08: çekirdek kodu */
    0x00CF92000000FFFF,         /* 0x10: çekirdek verisi */
    0x00CFF2000000FFFF,         /* 0x18: kullanıcı verisi */
    0x00AFFA000000FFFF,         /* 0x20: kullanıcı kodu */
    0, 0,                       /* 0x28: TSS (16 bayt; aşağıda doldurulur) */
};

static struct tss tss;
static uint8_t double_fault_stack[4096] __attribute__((aligned(16)));

#define TSS_TYPE_AVAILABLE 0x89 /* Var (P=1), 64-bit TSS */

void gdt_init(void)
{
    uint64_t base = (uint64_t)&tss, limit = sizeof(tss) - 1;
    tss.ist[0] = (uint64_t)double_fault_stack + sizeof(double_fault_stack);
    tss.iomap_base = sizeof(tss);       /* G/Ç izin tablosu yok: halka 3'te in/out yasak */
    gdt[5] = (limit & 0xFFFF) | ((base & 0xFFFFFF) << 16) | ((uint64_t)TSS_TYPE_AVAILABLE << 40) |
             ((limit >> 16 & 0xF) << 48) | ((base >> 24 & 0xFF) << 56);
    gdt[6] = base >> 32;

    struct { uint16_t limit; uint64_t base; } __attribute__((packed))
        gdtr = { sizeof(gdt) - 1, (uint64_t)gdt };

    /* CS doğrudan yazılamaz: far return (lretq) yığından yeni CS:RIP alır. */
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
