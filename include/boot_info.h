/*
 * boot_info.h — Bootloader ile kernel arasındaki sözleşme.
 *
 * boot/stage2.asm bu yapıyı 0x9000 adresine yazar, kernel'e atlarken adresini
 * RDI'ya koyar. Kernel firmware (BIOS) hakkında yalnızca bu yapıdan bilgi alır.
 * Alanların bayt ofsetleri stage2.asm'deki BI_* sabitleriyle aynı olmalı;
 * kernel/main.c'deki _Static_assert'ler bunu derleme anında denetler.
 */
#ifndef BOOT_INFO_H
#define BOOT_INFO_H

#include <stdint.h>

#define BOOT_INFO_MAGIC   0x4F464E49544F4F42ULL /* "BOOTINFO" (little-endian) */
#define BOOT_INFO_VERSION 1

/* E820 bellek türleri (BIOS'un verdiği numaralar, dönüştürülmeden). */
enum mem_type {
    MEM_USABLE           = 1, /* Boş RAM */
    MEM_RESERVED         = 2, /* Dokunma: BIOS, cihaz belleği... */
    MEM_ACPI_RECLAIMABLE = 3, /* ACPI tabloları; okunduktan sonra kullanılabilir */
    MEM_ACPI_NVS         = 4, /* ACPI'nin kalıcı alanı */
    MEM_BAD              = 5, /* Bozuk RAM */
};

/* Bir E820 girdisi (24 bayt). BIOS girdiyi doğrudan buraya yazar.
 * Liste sırasız olabilir, girdiler çakışabilir; listede olmayan yer "reserved"dır. */
struct mem_region {
    uint64_t base;
    uint64_t length;
    uint32_t type;      /* enum mem_type */
    uint32_t acpi_attr; /* ACPI 3.0 ek öznitelik */
};

/* VBE doğrusal framebuffer. base == 0 ise grafik modu açılamadı. */
struct framebuffer_info {
    uint64_t base;   /* Fiziksel adres */
    uint64_t size;   /* pitch * height */
    uint32_t width;
    uint32_t height;
    uint32_t pitch;  /* Bir satırın BAYT uzunluğu; width*4'ten büyük olabilir */
    uint32_t bpp;    /* Piksel başına bit (32 bekleniyor) */
    /* Piksel = (r << red_shift) | (g << green_shift) | (b << blue_shift) */
    uint8_t red_shift, red_size;
    uint8_t green_shift, green_size;
    uint8_t blue_shift, blue_size;
    uint8_t reserved[2];
};

struct boot_info {
    uint64_t magic;                 /* ofset  0 */
    uint32_t version;               /* ofset  8 */
    uint32_t reserved;              /* ofset 12 */
    struct framebuffer_info fb;     /* ofset 16 (40 bayt) */
    uint64_t mem_region_count;      /* ofset 56 */
    struct mem_region mem_map[];    /* ofset 64 */
};

#endif
