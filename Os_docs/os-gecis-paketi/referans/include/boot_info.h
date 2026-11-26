/*
 * boot_info.h — Bootloader ile kernel arasındaki sözleşme.
 *
 * Bootloader (boot/stage2.asm) bu yapıyı belleğe yazar, kernel okur.
 * Kernel'e atlanırken RDI = bu yapının adresi (0x9000).
 *
 * Kurallar:
 *  - Yalnızca sabit genişlikli tipler; işaretçi yok (adresler uint64_t).
 *  - Alanların bayt ofsetleri boot/stage2.asm'deki BI_* sabitleriyle AYNI olmalı.
 *    Yapıyı değiştirirsen ikisini birlikte değiştir; kernel/main.c'deki
 *    _Static_assert'ler uyuşmazlığı derleme anında yakalar.
 *  - Yapı değişirse BOOT_INFO_VERSION artırılır.
 */
#ifndef BOOT_INFO_H
#define BOOT_INFO_H

#include <stdint.h>

/* "BOOTINFO" ASCII baytlarının little-endian 64-bit karşılığı. */
#define BOOT_INFO_MAGIC   0x4F464E49544F4F42ULL
#define BOOT_INFO_VERSION 2

/* BIOS'un fiziksel adres haritası (INT 15h EAX=E820) böyle bir listedir.
 * Tip numaraları E820'ninkiyle aynıdır; bootloader girdileri olduğu gibi kopyalar. */
enum mem_type {
    MEM_USABLE = 1,             /* Boş RAM, kernel dilediğince kullanabilir */
    MEM_RESERVED = 2,           /* Dokunma (BIOS, cihaz belleği, bilinmeyen) */
    MEM_ACPI_RECLAIMABLE = 3,   /* ACPI tabloları; okunduktan sonra kullanılabilir */
    MEM_ACPI_NVS = 4,           /* ACPI'nin kalıcı alanı; asla dokunma */
    MEM_BAD = 5,                /* Bozuk RAM */
};

/* E820 girdisi: 24 bayt. Liste sıralı olmayabilir, girdiler çakışabilir
 * ve listede olmayan her yer "reserved" sayılmalıdır. */
struct mem_region {
    uint64_t base;      /* Fiziksel başlangıç adresi (sayfa sınırında olmayabilir!) */
    uint64_t length;    /* Bayt cinsinden uzunluk */
    uint32_t type;      /* enum mem_type */
    uint32_t acpi_attr; /* ACPI 3.0 ek öznitelik (bit 0 = 0 ise girdi yok sayılmalı) */
};

/*
 * Doğrusal framebuffer (VBE). Piksel formatı renk maskeleriyle tarif edilir:
 *   piksel = (r << red_shift) | (g << green_shift) | (b << blue_shift)
 * base == 0 ise grafik modu açılamadı demektir; yalnızca seri port kullanılır.
 */
struct framebuffer_info {
    uint64_t base;          /* Fiziksel adres */
    uint64_t size;          /* Bayt cinsinden toplam boyut (pitch * height) */
    uint32_t width;         /* Genişlik (piksel) */
    uint32_t height;        /* Yükseklik (piksel) */
    uint32_t pitch;         /* Bir satırın BAYT cinsinden uzunluğu (>= width * bpp/8) */
    uint32_t bpp;           /* Piksel başına bit (şimdilik hep 32) */
    uint8_t  red_shift,   red_size;
    uint8_t  green_shift, green_size;
    uint8_t  blue_shift,  blue_size;
    uint8_t  reserved[2];
};

struct boot_info {
    uint64_t magic;                 /* offset  0: BOOT_INFO_MAGIC */
    uint32_t version;               /* offset  8: BOOT_INFO_VERSION */
    uint32_t reserved0;             /* offset 12 */
    struct framebuffer_info fb;     /* offset 16 (40 bayt) */
    uint64_t mem_region_count;      /* offset 56: mem_map[] girdi sayısı */
    struct mem_region mem_map[];    /* offset 64: E820 girdileri (ham, sırasız olabilir) */
};

#endif /* BOOT_INFO_H */
