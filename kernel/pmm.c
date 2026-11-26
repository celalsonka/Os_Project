/*
 * pmm.c — Physical page allocator using a bitmap.
 *
 * One bit for every 4 KiB page: 1 = in use, 0 = free. 8 KiB of bitmap covers 256 MiB of RAM.
 * The bitmap is placed right after the kernel image.
 * The set-up order matters, because the BIOS list may be unsorted and overlapping:
 *   1) everything "in use"
 *   2) usable regions are freed (rounded INWARDS to page boundaries)
 *   3) other regions are marked in use again (rounded OUTWARDS): reserved always wins
 *   4) the low 1 MiB (BIOS areas, boot_info, loader tables) and kernel + bitmap are reserved
 * Sources: OSDev "Page Frame Allocation", "Detecting Memory (x86)".
 */
#include "pmm.h"

#include <stdbool.h>

#include "arch.h"
#include "panic.h"
#include "string.h"

#define LOW_MEMORY      0x100000    /* Never hand out the first 1 MiB */
#define E820_ATTR_VALID 1           /* ACPI 3.0: ignore the entry if bit 0 is clear */

extern char __kernel_start[], __kernel_end[];   /* linker.ld */

static uint8_t *bitmap;
static uint64_t page_count;         /* Pages covered by the bitmap */
static uint64_t free_count;
static uint64_t next_search;        /* Start searching here: after the last allocation */

static bool is_used(uint64_t page)
{
    return bitmap[page / 8] & (1 << (page % 8));
}

static void set_used(uint64_t page, bool used)
{
    if (is_used(page) == used)
        return;
    bitmap[page / 8] ^= 1 << (page % 8);
    free_count += used ? -1 : 1;
}

/* Marks the pages [first, last) (pages beyond the bitmap are ignored). */
static void mark(uint64_t first, uint64_t last, bool used)
{
    for (uint64_t p = first; p < last && p < page_count; p++)
        set_used(p, used);
}

static uint64_t page_down(uint64_t addr) { return addr / PAGE_SIZE; }
static uint64_t page_up(uint64_t addr) { return (addr + PAGE_SIZE - 1) / PAGE_SIZE; }

static bool region_valid(const struct mem_region *r)
{
    return r->length && (r->acpi_attr & E820_ATTR_VALID);
}

void pmm_init(const struct boot_info *bi)
{
    uint64_t top = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        if (region_valid(r) && r->type == MEM_USABLE && r->base + r->length > top)
            top = r->base + r->length;
    }
    page_count = page_down(top);
    bitmap = (uint8_t *)__kernel_end;           /* Page aligned (linker.ld) */
    uint64_t bitmap_bytes = (page_count + 7) / 8;
    memset(bitmap, 0xFF, bitmap_bytes);
    free_count = 0;

    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        if (region_valid(r) && r->type == MEM_USABLE)
            mark(page_up(r->base), page_down(r->base + r->length), false);
    }
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        if (region_valid(r) && r->type != MEM_USABLE)
            mark(page_down(r->base), page_up(r->base + r->length), true);
    }
    mark(0, page_down(LOW_MEMORY), true);
    mark(page_down((uint64_t)__kernel_start), page_up((uint64_t)bitmap + bitmap_bytes), true);
    next_search = page_down(LOW_MEMORY);
}

uint64_t pmm_alloc(void)
{
    uint64_t irq = arch_irq_save();
    for (uint64_t i = 0; i < page_count; i++) {
        uint64_t page = (next_search + i) % page_count;
        if (!is_used(page)) {
            set_used(page, true);
            next_search = page + 1;
            arch_irq_restore(irq);
            void *addr = (void *)(page * PAGE_SIZE);    /* RAM is identity mapped */
            memset(addr, 0, PAGE_SIZE);
            return (uint64_t)addr;
        }
    }
    arch_irq_restore(irq);
    return 0;               /* Page 0 is never handed out (low 1 MiB reserved), so 0 = failure */
}

void pmm_free(uint64_t addr)
{
    uint64_t page = addr / PAGE_SIZE;
    uint64_t irq = arch_irq_save();
    if (addr % PAGE_SIZE || page >= page_count || !is_used(page))
        panic("pmm_free: invalid or double free of 0x%lx", addr);
    set_used(page, false);
    arch_irq_restore(irq);
}

uint64_t pmm_free_pages(void)
{
    return free_count;
}
