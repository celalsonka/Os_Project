/*
 * fb.h — Doğrusal framebuffer'a çizim.
 *
 * Framebuffer: ekrandaki her pikselin bellekte bir karşılığı olan alan. Bir pikseli
 * değiştirmek için o adrese yazmak yeterli. Bootloader adresi ve biçimi boot_info'da verir.
 */
#ifndef FB_H
#define FB_H

#include <stdbool.h>
#include <stdint.h>

#include "boot_info.h"

/* Framebuffer kullanılabilir (var ve 32 bpp) ise true döndürür. */
bool fb_init(const struct framebuffer_info *info);
const struct framebuffer_info *fb_info(void);

/* 0xRRGGBB rengini framebuffer'ın piksel biçimine çevirir. */
uint32_t fb_color(uint32_t rgb);

void fb_fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color);

/* 1 bit/piksel bir resmi (ör. font glifi) çizer: bit 1 = fg, 0 = bg.
 * Her satır stride bayt; satır içinde en soldaki piksel en yüksek bittir. */
void fb_draw_bitmap(uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                    const uint8_t *bits, uint32_t stride, uint32_t fg, uint32_t bg);

#endif
