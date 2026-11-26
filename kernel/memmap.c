/*
 * memmap.c — Prints the physical memory map.
 *
 * The list comes straight from the BIOS: it may be unsorted and overlapping. The physical
 * memory manager (pmm.c) is what makes sense of it; this file only shows it.
 */
#include "memmap.h"

#include "kprintf.h"

#define KIB 1024ULL

static const char *type_name(uint32_t type)
{
    switch (type) {
    case MEM_USABLE:           return "Usable";
    case MEM_RESERVED:         return "Reserved";
    case MEM_ACPI_RECLAIMABLE: return "ACPI (reclaimable)";
    case MEM_ACPI_NVS:         return "ACPI NVS";
    case MEM_BAD:              return "Bad";
    default:                   return "Unknown";
    }
}

void memmap_print(const struct boot_info *bi)
{
    uint64_t usable = 0;
    kprintf("Memory map (E820, %llu regions):\n", (unsigned long long)bi->mem_region_count);
    kprintf("  %-18s %-18s %12s  %s\n", "Start", "End", "Size", "Type");
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        kprintf("  0x%016llx 0x%016llx %8llu KiB  %s\n",
                (unsigned long long)r->base, (unsigned long long)(r->base + r->length),
                (unsigned long long)(r->length / KIB), type_name(r->type));
        if (r->type == MEM_USABLE)
            usable += r->length;
    }
    kprintf("  Total usable: %llu KiB (%llu MiB)\n",
            (unsigned long long)(usable / KIB), (unsigned long long)(usable / KIB / KIB));
}
