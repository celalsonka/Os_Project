/*
 * boot_info.h — The contract between the loader and the kernel.
 *
 * boot/stage2.asm writes this structure at address 0x9000 and passes its address in RDI
 * when it jumps to the kernel. The kernel learns about the firmware (BIOS) only from here.
 * The byte offsets of the fields must match the BI_* constants in stage2.asm;
 * the _Static_asserts in kernel/main.c check this at compile time.
 */
#ifndef BOOT_INFO_H
#define BOOT_INFO_H

#include <stdint.h>

#define BOOT_INFO_MAGIC   0x4F464E49544F4F42ULL /* "BOOTINFO" (little-endian) */
#define BOOT_INFO_VERSION 1

/* E820 memory types (the BIOS's numbers, unchanged). */
enum mem_type {
    MEM_USABLE           = 1, /* Free RAM */
    MEM_RESERVED         = 2, /* Do not touch: BIOS, device memory ... */
    MEM_ACPI_RECLAIMABLE = 3, /* ACPI tables; usable once they have been read */
    MEM_ACPI_NVS         = 4, /* ACPI's persistent storage */
    MEM_BAD              = 5, /* Faulty RAM */
};

/* One E820 entry (24 bytes), written here directly by the BIOS. The list may be unsorted
 * and entries may overlap; anything not listed is "reserved". */
struct mem_region {
    uint64_t base;
    uint64_t length;
    uint32_t type;      /* enum mem_type */
    uint32_t acpi_attr; /* ACPI 3.0 extended attributes */
};

/* VBE linear framebuffer. base == 0 means no graphics mode could be set. */
struct framebuffer_info {
    uint64_t base;   /* Physical address */
    uint64_t size;   /* pitch * height */
    uint32_t width;
    uint32_t height;
    uint32_t pitch;  /* BYTES per line; may be larger than width*4 */
    uint32_t bpp;    /* Bits per pixel (32 expected) */
    /* Pixel = (r << red_shift) | (g << green_shift) | (b << blue_shift) */
    uint8_t red_shift, red_size;
    uint8_t green_shift, green_size;
    uint8_t blue_shift, blue_size;
    uint8_t reserved[2];
};

struct boot_info {
    uint64_t magic;                 /* offset  0 */
    uint32_t version;               /* offset  8 */
    uint32_t reserved;              /* offset 12 */
    struct framebuffer_info fb;     /* offset 16 (40 bytes) */
    uint64_t mem_region_count;      /* offset 56 */
    struct mem_region mem_map[];    /* offset 64 */
};

#endif
