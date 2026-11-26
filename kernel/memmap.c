/*
 * memmap.c — Fiziksel bellek haritasının gösterimi.
 *
 * Liste BIOS'tan olduğu gibi gelir: sırasız ve çakışık olabilir. Şimdilik yalnızca
 * gösteriyoruz; sıralama/birleştirme fiziksel bellek yöneticisiyle gelecek.
 */
#include "memmap.h"

#include "kprintf.h"

#define KIB 1024ULL

static const char *type_name(uint32_t type)
{
    switch (type) {
    case MEM_USABLE:           return "Kullanılabilir";
    case MEM_RESERVED:         return "Ayrılmış";
    case MEM_ACPI_RECLAIMABLE: return "ACPI (geri alınabilir)";
    case MEM_ACPI_NVS:         return "ACPI NVS";
    case MEM_BAD:              return "Bozuk";
    default:                   return "Bilinmeyen";
    }
}

void memmap_print(const struct boot_info *bi)
{
    uint64_t usable = 0;
    kprintf("Bellek haritası (E820, %llu bölge):\n",
            (unsigned long long)bi->mem_region_count);
    kprintf("  %-18s %-18s %12s  %s\n", "Başlangıç", "Bitiş", "Boyut", "Tür");
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        kprintf("  0x%016llx 0x%016llx %8llu KiB  %s\n",
                (unsigned long long)r->base, (unsigned long long)(r->base + r->length),
                (unsigned long long)(r->length / KIB), type_name(r->type));
        if (r->type == MEM_USABLE)
            usable += r->length;
    }
    kprintf("  Kullanılabilir toplam: %llu KiB (%llu MiB)\n",
            (unsigned long long)(usable / KIB), (unsigned long long)(usable / KIB / KIB));
}
