/*
 * main.c — Kernel'in mimariden bağımsız giriş noktası.
 *
 * arch/x86_64/entry.asm yığını ve .bss'i hazırlayıp buraya gelir. Sıra önemli:
 *   seri port, ekran        -> hata olursa görebilelim
 *   GDT/IDT/PIC (arch_init) -> işlemci hataları artık raporlanır
 *   PMM -> sayfalama -> heap -> görevler (her biri bir öncekinin üstüne kurulur)
 *   testler, disk, kesmeleri aç -> komut satırı (ilk görev "kabuk" olarak devam eder)
 */
#include <stddef.h>

#include "arch.h"
#include "boot_info.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "fs.h"
#include "heap.h"
#include "kprintf.h"
#include "pmm.h"
#include "panic.h"
#include "selftest.h"
#include "shell.h"
#include "task.h"

/* boot_info düzeni boot/stage2.asm'deki BI_* sabitleriyle aynı olmalı. */
_Static_assert(offsetof(struct boot_info, version) == 8, "BI_VERSION");
_Static_assert(offsetof(struct boot_info, fb) == 16, "BI_FB_BASE");
_Static_assert(offsetof(struct boot_info, fb.width) == 32, "BI_FB_WIDTH");
_Static_assert(offsetof(struct boot_info, fb.bpp) == 44, "BI_FB_BPP");
_Static_assert(offsetof(struct boot_info, fb.red_shift) == 48, "BI_FB_COLORS");
_Static_assert(offsetof(struct boot_info, mem_region_count) == 56, "BI_MEM_COUNT");
_Static_assert(offsetof(struct boot_info, mem_map) == 64, "BI_MEM_MAP");
_Static_assert(sizeof(struct mem_region) == 24, "E820 girdisi 24 bayt");

_Noreturn void kernel_main(struct boot_info *bi);

static void print_banner(void)
{
    const char *title = "Sıfırdan İşletim Sistemi (x86_64, BIOS)";
    fbcon_set_color(COLOR_LIGHT_CYAN, COLOR_BLACK);
    kprintf("┌──────────────────────────────────────────┐\n");
    kprintf("│ %-40s │\n", title);
    kprintf("└──────────────────────────────────────────┘\n");
    fbcon_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
    kprintf("Türkçe: çÇ ğĞ ıİ öÖ şŞ üÜ   Renkler: ");
    for (int c = 0; c < 16; c++) {
        fbcon_set_color((enum color)c, COLOR_BLACK);
        kprintf("██");
    }
    fbcon_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
    kprintf("\n\n");
}

void kernel_main(struct boot_info *bi)
{
    arch_serial_init();
    if (bi->magic != BOOT_INFO_MAGIC || bi->version != BOOT_INFO_VERSION)
        panic("boot_info gecersiz (magic 0x%llx, surum %u)",
              (unsigned long long)bi->magic, bi->version);

    if (!font_select(DEFAULT_FONT))
        panic("varsayilan font yuklenemedi");
    if (fb_init(&bi->fb))
        fbcon_init();
    else
        kprintf("Uyari: framebuffer yok, yalnizca seri port kullaniliyor\n");

    arch_init();
    pmm_init(bi);
    arch_paging_init(bi);
    heap_init();
    task_init();

    print_banner();
    selftest_run();
    kprintf("Bellek: %lu MiB boş, kesmeler, sayfalama, heap ve görevler hazır\n",
            pmm_free_pages() * PAGE_SIZE / (1024 * 1024));
    if (fs_init())
        kprintf("Disk: dosya sistemi okundu ('dosyalar' yazın)\n");
    else
        kprintf("Disk: dosya sistemi bulunamadı\n");
    arch_enable_interrupts();
    kprintf("Kernel hazir.\n");
    shell_run(bi);
}
