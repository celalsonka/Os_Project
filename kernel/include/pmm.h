/*
 * pmm.h — Fiziksel bellek yöneticisi (Physical Memory Manager).
 *
 * RAM'i 4 KiB'lık sayfa çerçevelerine böler ve hangisinin boş olduğunu tutar.
 * Sayfa tabloları, heap ve programlar belleği buradan alır.
 */
#ifndef PMM_H
#define PMM_H

#include <stdint.h>

#include "boot_info.h"

void pmm_init(const struct boot_info *bi);

/* Sıfırlanmış bir sayfa ayırır, fiziksel adresini döndürür; bellek yoksa 0. */
uint64_t pmm_alloc(void);
void pmm_free(uint64_t addr);

uint64_t pmm_free_pages(void);

#endif
