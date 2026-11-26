/*
 * memmap.h — BIOS'tan gelen (E820) fiziksel bellek haritası.
 * İleride fiziksel bellek yöneticisi haritayı buradan okuyacak.
 */
#ifndef MEMMAP_H
#define MEMMAP_H

#include "boot_info.h"

/* Haritayı tablo olarak yazdırır ve kullanılabilir RAM toplamını verir. */
void memmap_print(const struct boot_info *bi);

#endif
