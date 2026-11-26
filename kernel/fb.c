/*
 * fb.c — Framebuffer'a piksel düzeyinde çizim.
 *
 * Piksel (x, y)'nin adresi: base + y * pitch + x * 4. Pitch (satır başına bayt)
 * genişlik*4'ten büyük olabilir, bu yüzden satır adresi hep pitch ile hesaplanır.
 * Bootloader ilk 4 GiB'ı birebir eşlediği için fiziksel adres doğrudan kullanılabilir.
 */
#include "fb.h"

static struct framebuffer_info fb;     /* base == 0: framebuffer yok */

bool fb_init(const struct framebuffer_info *info)
{
    if (info->base == 0 || info->bpp != 32)
        return false;
    fb = *info;
    return true;
}

const struct framebuffer_info *fb_info(void)
{
    return &fb;
}

uint32_t fb_color(uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    return (r << fb.red_shift) | (g << fb.green_shift) | (b << fb.blue_shift);
}

static uint32_t *row(uint32_t y)
{
    return (uint32_t *)(uintptr_t)(fb.base + (uint64_t)y * fb.pitch);
}

/* Ekran dışına taşan çizimi reddet: yanlış bir adres belleği bozardı. */
static bool fits(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    return fb.base && x + w <= fb.width && y + h <= fb.height;
}

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    if (!fits(x, y, w, h))
        return;
    for (uint32_t j = 0; j < h; j++) {
        uint32_t *p = row(y + j) + x;
        for (uint32_t i = 0; i < w; i++)
            p[i] = color;
    }
}

void fb_draw_bitmap(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                    const uint8_t *bits, uint32_t stride, uint32_t fg, uint32_t bg)
{
    if (!fits(x, y, w, h))
        return;
    for (uint32_t j = 0; j < h; j++) {
        uint32_t *p = row(y + j) + x;
        const uint8_t *line = bits + j * stride;
        for (uint32_t i = 0; i < w; i++)
            p[i] = (line[i / 8] & (0x80 >> (i % 8))) ? fg : bg;
    }
}
