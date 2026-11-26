/*
 * pmm.h — The physical memory manager.
 *
 * Divides RAM into 4 KiB page frames and keeps track of which ones are free.
 * Page tables, the heap and programs get their memory from here.
 */
#ifndef PMM_H
#define PMM_H

#include <stdint.h>

#include "boot_info.h"

void pmm_init(const struct boot_info *bi);

/* Allocates a zeroed page and returns its physical address; 0 if memory is full. */
uint64_t pmm_alloc(void);
void pmm_free(uint64_t addr);

uint64_t pmm_free_pages(void);

#endif
