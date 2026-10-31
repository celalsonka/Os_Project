/*
 * main.c — Kernel'in mimariden bağımsız giriş noktası.
 *
 * Aşama 2: Bootloader'ın devrettiği kontrolü alır ve devrin doğru
 * yapıldığını kanıtlar:
 *   - boot_info'nun sihirli sayısını/sürümünü doğrular,
 *   - boot_info içeriğini (bellek haritası, framebuffer, ACPI) seri porta yazar,
 *   - firmware'in yardımı olmadan framebuffer'a çizer.
 * Burada firmware (UEFI) yok: tüm bilgi boot_info'dan gelir.
 */
#include <stddef.h>
#include <stdint.h>
#include "boot_info.h"
#include "arch.h"

void kernel_main(struct boot_info *bi);

/* ---------- Seri port üzerinden basit metin çıkışı ---------- */

static void serial_puts(const char *s)
{
    for (; *s; s++) {
        if (*s == '\n')
            arch_serial_putc('\r');  /* Terminaller satır başı için CR+LF bekler */
        arch_serial_putc(*s);
    }
}

/* Sayıyı onaltılık yazar; digits kadar basamağa sıfırla tamamlar. */
static void serial_put_hex(uint64_t v, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    char buf[16];
    serial_puts("0x");
    for (int i = digits - 1; i >= 0; i--) {
        buf[i] = hex[v & 0xF];
        v >>= 4;
    }
    for (int i = 0; i < digits; i++)
        arch_serial_putc(buf[i]);
}

/* Sayıyı onluk yazar; width'ten kısaysa soldan boşlukla doldurur. */
static void serial_put_dec(uint64_t v, int width)
{
    char buf[20];
    int n = 0;
    do {
        buf[n++] = (char)('0' + v % 10);  /* Basamaklar tersten üretilir */
        v /= 10;
    } while (v != 0);
    for (int i = n; i < width; i++)
        arch_serial_putc(' ');
    while (n > 0)
        arch_serial_putc(buf[--n]);
}

/* Boyutu KiB veya MiB olarak yazar. */
static void serial_put_size(uint64_t bytes)
{
    if (bytes >= 1024 * 1024) {
        serial_put_dec(bytes / (1024 * 1024), 6);
        serial_puts(" MiB");
    } else {
        serial_put_dec(bytes / 1024, 6);
        serial_puts(" KiB");
    }
}

static const char *mem_type_name(uint32_t type)
{
    switch (type) {
    case MEM_USABLE:                 return "Usable            ";
    case MEM_RESERVED:               return "Reserved          ";
    case MEM_ACPI_RECLAIMABLE:       return "ACPI reclaimable  ";
    case MEM_ACPI_NVS:               return "ACPI NVS          ";
    case MEM_MMIO:                   return "MMIO              ";
    case MEM_BAD:                    return "Bad               ";
    case MEM_BOOTLOADER_RECLAIMABLE: return "Boot reclaimable  ";
    case MEM_KERNEL:                 return "Kernel            ";
    default:                         return "(bilinmeyen)      ";
    }
}

/* ---------- Framebuffer ---------- */

/* 8 bitlik R,G,B değerlerini framebuffer'ın piksel formatına çevirir.
 * Renk kanalı 8 bitten darsa (ör. 5 bit) üstteki bitler alınır. */
static uint32_t fb_color(const struct framebuffer_info *fb, uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)(r >> (8 - fb->red_size))   << fb->red_shift) |
           ((uint32_t)(g >> (8 - fb->green_size)) << fb->green_shift) |
           ((uint32_t)(b >> (8 - fb->blue_size))  << fb->blue_shift);
}

/* Dikdörtgen doldurur; ekran dışına taşan kısım kırpılır. */
static void fb_fill_rect(const struct framebuffer_info *fb, uint32_t x, uint32_t y,
                         uint32_t w, uint32_t h, uint32_t color)
{
    if (x >= fb->width || y >= fb->height)
        return;
    if (w > fb->width - x)
        w = fb->width - x;
    if (h > fb->height - y)
        h = fb->height - y;

    for (uint32_t row = y; row < y + h; row++) {
        /* Satır adresi = taban + satır * pitch (pitch BAYT cinsinden) */
        volatile uint32_t *line =
            (volatile uint32_t *)(uintptr_t)(fb->base + (uint64_t)row * fb->pitch);
        for (uint32_t col = x; col < x + w; col++)
            line[col] = color;
    }
}

static void draw_screen(const struct framebuffer_info *fb)
{
    const uint32_t square = 40, gap = 10, margin = 10;

    /* Şimdilik yalnızca 32 bit piksel destekleniyor. */
    if (fb->base == 0 || fb->bpp != 32) {
        serial_puts("Framebuffer yok ya da 32 bpp degil, cizim atlandi\n");
        return;
    }

    /* Tüm ekranı lacivert yap: bootloader'ın yazıları silinir. Ekran böyle
     * görünüyorsa kernel framebuffer'ı firmware olmadan kullanabiliyor demektir. */
    fb_fill_rect(fb, 0, 0, fb->width, fb->height, fb_color(fb, 0x10, 0x20, 0x40));

    /* Sağ üstte kırmızı-yeşil-mavi kareler: renk maskeleri doğruysa
     * bu sırayla ve bu renklerde görünürler. */
    uint32_t colors[3] = {
        fb_color(fb, 0xFF, 0x00, 0x00),
        fb_color(fb, 0x00, 0xFF, 0x00),
        fb_color(fb, 0x00, 0x00, 0xFF),
    };
    if (fb->width < margin + 3 * square + 2 * gap)
        return;  /* Ekran çok dar */
    uint32_t x0 = fb->width - margin - 3 * square - 2 * gap;
    for (uint32_t c = 0; c < 3; c++)
        fb_fill_rect(fb, x0 + c * (square + gap), margin, square, square, colors[c]);

    /* Sol üstte beyaz bir şerit: "kernel çizdi" işareti */
    fb_fill_rect(fb, margin, margin, 200, 8, fb_color(fb, 0xFF, 0xFF, 0xFF));
}

/* ---------- Giriş noktası ---------- */

/* arch/x86_64/entry.asm buraya, kendi yığınını kurduktan sonra gelir. */
void kernel_main(struct boot_info *bi)
{
    arch_serial_init();
    serial_puts("\n=== Kernel basladi ===\n");

    /* Yanlış bir adres ya da eski bir bootloader ile gelmiş olabiliriz. */
    if (bi == NULL || bi->magic != BOOT_INFO_MAGIC) {
        serial_puts("HATA: boot_info gecersiz (magic yanlis)\n");
        return;
    }
    if (bi->version != BOOT_INFO_VERSION) {
        serial_puts("HATA: boot_info surumu uyumsuz\n");
        return;
    }

    serial_puts("boot_info    : ");
    serial_put_hex((uint64_t)(uintptr_t)bi, 16);
    serial_puts("\nKernel       : ");
    serial_put_hex(bi->kernel_phys_base, 8);
    serial_puts(" - ");
    serial_put_hex(bi->kernel_phys_base + bi->kernel_phys_size, 8);
    serial_puts("\nACPI RSDP    : ");
    serial_put_hex(bi->acpi_rsdp, 8);
    serial_puts("\nFramebuffer  : ");
    serial_put_dec(bi->fb.width, 0);
    serial_puts("x");
    serial_put_dec(bi->fb.height, 0);
    serial_puts(", pitch ");
    serial_put_dec(bi->fb.pitch, 0);
    serial_puts(", ");
    serial_put_dec(bi->fb.bpp, 0);
    serial_puts(" bpp, R/G/B kaydirma ");
    serial_put_dec(bi->fb.red_shift, 0);
    serial_puts("/");
    serial_put_dec(bi->fb.green_shift, 0);
    serial_puts("/");
    serial_put_dec(bi->fb.blue_shift, 0);
    serial_puts(", adres ");
    serial_put_hex(bi->fb.base, 8);
    serial_puts("\n");

    /* Bellek haritası: bootloader UEFI haritasını sadeleştirip birleştirdi. */
    serial_puts("\n--- Bellek haritasi (");
    serial_put_dec(bi->mem_region_count, 0);
    serial_puts(" bolge) ---\n");
    uint64_t usable = 0, reclaimable = 0;
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        serial_put_dec(i, 3);
        serial_puts("  ");
        serial_put_hex(r->base, 16);
        serial_puts(" - ");
        serial_put_hex(r->base + r->length, 16);
        serial_puts("  ");
        serial_put_size(r->length);
        serial_puts("  ");
        serial_puts(mem_type_name(r->type));
        serial_puts("\n");
        if (r->type == MEM_USABLE)
            usable += r->length;
        else if (r->type == MEM_BOOTLOADER_RECLAIMABLE)
            reclaimable += r->length;
    }
    serial_puts("Usable           : ");
    serial_put_size(usable);
    serial_puts("\nBoot reclaimable : ");
    serial_put_size(reclaimable);
    serial_puts("\n");

    draw_screen(&bi->fb);

    /* Test betiği (run.sh --test) seri port logunda bu satırı arar. */
    serial_puts("\nKernel: Asama 2 tamamlandi\n");
}
