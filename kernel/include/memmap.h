/*
 * memmap.h — The physical memory map from the BIOS (E820).
 */
#ifndef MEMMAP_H
#define MEMMAP_H

#include "boot_info.h"

/* Prints the map as a table with the total usable RAM. */
void memmap_print(const struct boot_info *bi);

#endif
