/*
 * main.c — Kernel'in mimariden bağımsız giriş noktası.
 *
 * Buraya gelindiğinde: mimariye özel giriş kodu (arch/<mimari>/entry.*)
 * kendi yığınını kurmuş ve .bss'i sıfırlamıştır; yani standart bir C ortamı
 * vardır (libc hariç). Firmware (UEFI) yok: tüm bilgi boot_info'dan gelir.
 *
 * Bu dosyada inline asm, port I/O, özel register erişimi YOKTUR;
 * donanıma yalnızca arch.h arayüzü üzerinden dokunulur.
 */
#include <stddef.h>
#include <stdint.h>
#include "boot_info.h"
#include "arch.h"
#include "fb.h"
#include "kprintf.h"
#include "panic.h"
#include "selftest.h"

/* Linker script'in tanımladığı semboller. Değerleri yoktur, yalnızca
 * ADRESLERİ anlamlıdır: &__kernel_start kernel'in ilk baytının adresidir. */
extern char __kernel_start[], __kernel_end[];
extern char __bss_start[], __bss_end[];

_Noreturn void kernel_main(struct boot_info *bi);

static const char *mem_type_name(uint32_t type)
{
    switch (type) {
    case MEM_USABLE:                 return "Usable";
    case MEM_RESERVED:               return "Reserved";
    case MEM_ACPI_RECLAIMABLE:       return "ACPI reclaimable";
    case MEM_ACPI_NVS:               return "ACPI NVS";
    case MEM_MMIO:                   return "MMIO";
    case MEM_BAD:                    return "Bad";
    case MEM_BOOTLOADER_RECLAIMABLE: return "Boot reclaimable";
    case MEM_KERNEL:                 return "Kernel";
    default:                         return "(bilinmeyen)";
    }
}

/* Boyutu okunabilir birimle yazar (KiB / MiB). */
static void print_size(uint64_t bytes)
{
    if (bytes >= 1024 * 1024)
        kprintf("%6llu MiB", (unsigned long long)(bytes / (1024 * 1024)));
    else
        kprintf("%6llu KiB", (unsigned long long)(bytes / 1024));
}

static void print_boot_info(const struct boot_info *bi)
{
    const struct framebuffer_info *fb = &bi->fb;

    kprintf("boot_info    : %p\n", (const void *)bi);
    kprintf("Kernel       : 0x%08llx - 0x%08llx (bss 0x%08llx - 0x%08llx)\n",
            (unsigned long long)(uintptr_t)__kernel_start,
            (unsigned long long)(uintptr_t)__kernel_end,
            (unsigned long long)(uintptr_t)__bss_start,
            (unsigned long long)(uintptr_t)__bss_end);
    kprintf("ACPI RSDP    : 0x%08llx\n", (unsigned long long)bi->acpi_rsdp);
    kprintf("Framebuffer  : %ux%u, pitch %u, %u bpp, R/G/B kaydirma %u/%u/%u, adres 0x%llx\n",
            fb->width, fb->height, fb->pitch, fb->bpp,
            fb->red_shift, fb->green_shift, fb->blue_shift,
            (unsigned long long)fb->base);

    kprintf("\n--- Bellek haritasi (%llu bolge) ---\n",
            (unsigned long long)bi->mem_region_count);
    uint64_t usable = 0, reclaimable = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        kprintf("%3llu  0x%016llx - 0x%016llx ", (unsigned long long)i,
                (unsigned long long)r->base, (unsigned long long)(r->base + r->length));
        print_size(r->length);
        kprintf("  %s\n", mem_type_name(r->type));
        if (r->type == MEM_USABLE)
            usable += r->length;
        else if (r->type == MEM_BOOTLOADER_RECLAIMABLE)
            reclaimable += r->length;
    }
    kprintf("Usable           : ");
    print_size(usable);
    kprintf("\nBoot reclaimable : ");
    print_size(reclaimable);
    kprintf("\n");
}

static void draw_screen(void)
{
    const uint32_t square = 40, gap = 10, margin = 10;

    /* Tüm ekranı lacivert yap: bootloader'ın yazıları silinir. */
    fb_clear(fb_rgb(0x10, 0x20, 0x40));

    /* Sağ üstte kırmızı-yeşil-mavi kareler: renk maskeleri doğruysa
     * bu sırayla ve bu renklerde görünürler. */
    const uint32_t colors[3] = {
        fb_rgb(0xFF, 0x00, 0x00), fb_rgb(0x00, 0xFF, 0x00), fb_rgb(0x00, 0x00, 0xFF),
    };
    if (fb_width() >= margin + 3 * square + 2 * gap) {
        uint32_t x0 = fb_width() - margin - 3 * square - 2 * gap;
        for (uint32_t c = 0; c < 3; c++)
            fb_fill_rect(x0 + c * (square + gap), margin, square, square, colors[c]);
    }

    /* Sol üstte beyaz bir şerit: "kernel çizdi" işareti */
    fb_fill_rect(margin, margin, 200, 8, fb_rgb(0xFF, 0xFF, 0xFF));
}

/* arch/<mimari>/entry.* buraya, yığını kurup .bss'i sıfırladıktan sonra gelir. */
_Noreturn void kernel_main(struct boot_info *bi)
{
    arch_early_init();  /* Seri port: bundan sonra kprintf çalışır */
    kprintf("\n=== Kernel basladi ===\n");

    /* Yanlış bir adres ya da uyumsuz bir bootloader ile gelmiş olabiliriz. */
    if (bi == NULL || bi->magic != BOOT_INFO_MAGIC)
        panic("boot_info gecersiz (adres %p)", (void *)bi);
    if (bi->version != BOOT_INFO_VERSION)
        panic("boot_info surumu %u, beklenen %u", bi->version, BOOT_INFO_VERSION);

    /* Kendi kütüphanemiz (kprintf, string) doğru çalışıyor mu? */
    if (!selftest_run())
        panic("selftest basarisiz");

    print_boot_info(bi);

    if (fb_init(&bi->fb))
        draw_screen();
    else
        kprintf("Framebuffer desteklenmiyor, cizim atlandi\n");

    /* Test betiği (run.sh --test) seri port logunda bu satırı arar. */
    kprintf("\nKernel: Asama 3 tamamlandi\n");

    /* Yapacak iş kalmadı (henüz zamanlayıcı/görev yok): işlemciyi durdur. */
    arch_halt();
}
