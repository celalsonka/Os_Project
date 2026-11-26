/*
 * pmm.c — Bitmap ile fiziksel sayfa ayırıcı.
 *
 * Her 4 KiB sayfa için bir bit: 1 = kullanımda, 0 = boş. 256 MiB RAM için 8 KiB bitmap
 * yeter. Bitmap, kernel imajının hemen arkasına konur.
 * Kurulum sırası önemli, çünkü BIOS'un listesi sırasız ve çakışık olabilir:
 *   1) her şey "kullanımda"
 *   2) kullanılabilir bölgeler boşaltılır (sayfa sınırına İÇE yuvarlanarak)
 *   3) diğer bölgeler yeniden kullanımda yapılır (DIŞA yuvarlanarak): ayrılmış olan kazanır
 *   4) alt 1 MiB (BIOS alanları, boot_info, bootloader tabloları) ve kernel + bitmap ayrılır
 * Kaynak: OSDev "Page Frame Allocation", "Detecting Memory (x86)".
 */
#include "pmm.h"

#include <stdbool.h>

#include "arch.h"
#include "panic.h"
#include "string.h"

#define LOW_MEMORY      0x100000    /* İlk 1 MiB'a hiç dokunma */
#define E820_ATTR_VALID 1           /* ACPI 3.0: bit 0 temizse girdi yok sayılmalı */

extern char __kernel_start[], __kernel_end[];   /* linker.ld */

static uint8_t *bitmap;
static uint64_t page_count;         /* Bitmap'in kapsadığı sayfa sayısı */
static uint64_t free_count;
static uint64_t next_search;        /* Aramaya buradan başla: son ayrılanın arkası */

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

/* [first, last) sayfa aralığını işaretle (bitmap dışında kalanlar yok sayılır). */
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
    bitmap = (uint8_t *)__kernel_end;           /* Sayfa hizalı (linker.ld) */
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
            void *addr = (void *)(page * PAGE_SIZE);    /* RAM birebir eşli */
            memset(addr, 0, PAGE_SIZE);
            return (uint64_t)addr;
        }
    }
    arch_irq_restore(irq);
    return 0;               /* Sayfa 0 hiç verilmez (alt 1 MiB ayrılmış), bu yüzden 0 = hata */
}

void pmm_free(uint64_t addr)
{
    uint64_t page = addr / PAGE_SIZE;
    uint64_t irq = arch_irq_save();
    if (addr % PAGE_SIZE || page >= page_count || !is_used(page))
        panic("pmm_free: gecersiz ya da cift serbest birakma 0x%lx", addr);
    set_used(page, false);
    arch_irq_restore(irq);
}

uint64_t pmm_free_pages(void)
{
    return free_count;
}
