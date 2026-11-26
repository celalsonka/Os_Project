/*
 * fb.c — Pixel-level drawing on the framebuffer.
 *
 * The address of pixel (x, y) is base + y * pitch + x * 4. The pitch (bytes per line) may
 * be larger than width*4, so line addresses are always computed with the pitch.
 * The framebuffer is identity mapped, so its physical address can be used directly.
 */
#include "fb.h"

static struct framebuffer_info fb;     /* base == 0: no framebuffer */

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

/* Refuse drawing outside the screen: a wrong address would corrupt memory. */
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
