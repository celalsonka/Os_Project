/*
 * fbcon.h — Framebuffer üzerinde metin konsolu.
 *
 * Ekran, etkin fontun glif boyutunda hücrelerden oluşan bir ızgaradır.
 * Girdi UTF-8 bayt akışıdır; '\n', '\r', '\t', '\b' anlaşılır, ekran dolunca yukarı kayar.
 */
#ifndef FBCON_H
#define FBCON_H

#include <stdbool.h>
#include <stdint.h>

/* Klasik 16 renkli VGA paleti */
enum color {
    COLOR_BLACK, COLOR_BLUE, COLOR_GREEN, COLOR_CYAN,
    COLOR_RED, COLOR_MAGENTA, COLOR_BROWN, COLOR_LIGHT_GRAY,
    COLOR_DARK_GRAY, COLOR_LIGHT_BLUE, COLOR_LIGHT_GREEN, COLOR_LIGHT_CYAN,
    COLOR_LIGHT_RED, COLOR_LIGHT_MAGENTA, COLOR_YELLOW, COLOR_WHITE,
};

/* Izgarayı etkin fonta göre kurar ve ekranı temizler (font değişince de çağrılır).
 * fb_init başarısızsa çağrılmaz; o zaman diğer fonksiyonlar hiçbir şey yapmaz. */
void fbcon_init(void);

void fbcon_putc(char c);
void fbcon_clear(void);
void fbcon_set_color(enum color fg, enum color bg);

/* İmleci (ters renkli hücre) gösterir/gizler. */
void fbcon_cursor(bool visible);

uint32_t fbcon_cols(void);
uint32_t fbcon_rows(void);

#endif
