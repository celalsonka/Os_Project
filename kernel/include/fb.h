/*
 * fb.h — Drawing on the linear framebuffer.
 *
 * Framebuffer: memory in which every pixel of the screen has its own location; writing
 * there changes the pixel. The loader passes its address and format in boot_info.
 */
#ifndef FB_H
#define FB_H

#include <stdbool.h>
#include <stdint.h>

#include "boot_info.h"

/* Returns true if the framebuffer is usable (present and 32 bpp). */
bool fb_init(const struct framebuffer_info *info);
const struct framebuffer_info *fb_info(void);

/* Converts a 0xRRGGBB colour into the framebuffer's pixel format. */
uint32_t fb_color(uint32_t rgb);

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);

/* Draws a 1-bit-per-pixel image (e.g. a font glyph): bit 1 = fg, 0 = bg.
 * Each row is stride bytes; the leftmost pixel of a row is the highest bit. */
void fb_draw_bitmap(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                    const uint8_t *bits, uint32_t stride, uint32_t fg, uint32_t bg);

/* Draws a w x h image of 0xRRGGBB pixels (rows one after another), enlarged by the largest
 * whole number that fits the screen and centred. Used by programs (SYS_DRAW). */
void fb_draw_image(const uint32_t *pixels, uint32_t w, uint32_t h);

#endif
