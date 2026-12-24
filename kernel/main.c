/*
 * main.c — The architecture-independent entry point of the kernel.
 *
 * arch/x86_64/entry.asm sets up the stack and .bss and comes here. The order matters:
 *   serial port, screen      -> so that errors can be seen
 *   GDT/IDT/PIC (arch_init)  -> CPU exceptions are reported from now on
 *   PMM -> paging -> heap -> tasks (each one builds on the previous)
 *   self-tests, disks, enable interrupts, USB keyboard -> command line (the "shell" task)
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
#include "panic.h"
#include "pmm.h"
#include "selftest.h"
#include "shell.h"
#include "task.h"
#include "usb.h"

/* The boot_info layout must match the BI_* constants in boot/stage2.asm. */
_Static_assert(offsetof(struct boot_info, version) == 8, "BI_VERSION");
_Static_assert(offsetof(struct boot_info, fb) == 16, "BI_FB_BASE");
_Static_assert(offsetof(struct boot_info, fb.width) == 32, "BI_FB_WIDTH");
_Static_assert(offsetof(struct boot_info, fb.bpp) == 44, "BI_FB_BPP");
_Static_assert(offsetof(struct boot_info, fb.red_shift) == 48, "BI_FB_COLORS");
_Static_assert(offsetof(struct boot_info, mem_region_count) == 56, "BI_MEM_COUNT");
_Static_assert(offsetof(struct boot_info, mem_map) == 64, "BI_MEM_MAP");
_Static_assert(sizeof(struct mem_region) == 24, "an E820 entry is 24 bytes");

static void print_banner(void)
{
    char title[48];
    ksnprintf(title, sizeof(title), "A from-scratch OS (%s)", arch_name);
    fbcon_set_color(COLOR_LIGHT_CYAN, COLOR_BLACK);
    kprintf("┌──────────────────────────────────────────┐\n");
    kprintf("│ %-40s │\n", title);
    kprintf("└──────────────────────────────────────────┘\n");
    fbcon_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
    kprintf("UTF-8: çÇ ğĞ ıİ öÖ şŞ üÜ   Colors: ");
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
        panic("invalid boot_info (magic 0x%llx, version %u)",
              (unsigned long long)bi->magic, bi->version);

    if (!font_select(DEFAULT_FONT))
        panic("cannot load the default font");
    if (fb_init(&bi->fb))
        fbcon_init();
    else
        kprintf("Warning: no framebuffer, using the serial port only\n");

    arch_init();
    pmm_init(bi);
    arch_paging_init(bi);
    heap_init();
    task_init();

    print_banner();
    selftest_run();
    kprintf("Memory: %lu MiB free; interrupts, paging, heap and tasks ready\n",
            pmm_free_pages() * PAGE_SIZE / (1024 * 1024));
    fs_init();
    arch_enable_interrupts();
    usb_init();                         /* Needs the timer: it waits for USB devices */
    kprintf("Kernel ready.\n");
    shell_run(bi);
}
