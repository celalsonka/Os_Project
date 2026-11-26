/*
 * font.h — Kernel'e gömülü PSF bitmap fontları ve aralarında geçiş.
 *
 * PSF (PC Screen Font), Linux konsolunun font biçimidir: her karakter (glif) sabit
 * boyutlu bir bit resmidir; dosya sonundaki Unicode tablosu hangi glifin hangi
 * karakter(ler)i çizdiğini söyler.
 */
#ifndef FONT_H
#define FONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct font {
    const char *name;
    uint32_t width, height;     /* Glif boyutu (piksel) */
    uint32_t stride;            /* Glif satırı başına bayt: (width + 7) / 8 */
    uint32_t glyph_size;        /* Glif başına bayt */
    uint32_t glyph_count;
    const uint8_t *glyphs;      /* İlk glifin başı */
};

#define DEFAULT_FONT "terminus16"

/* Adı verilen gömülü fontu etkin yapar; bilinmiyor/bozuksa false döner. */
bool font_select(const char *name);
const struct font *font_current(void);

/* i. gömülü fontun adı; i sınır dışındaysa NULL (listeleme için). */
const char *font_name(size_t i);

/* Kod noktasının etkin fonttaki glifi. Fontta yoksa yedek glif (U+FFFD ya da '?'). */
const uint8_t *font_glyph(uint32_t cp);

/* Kod noktasının fontta kendi glifi var mı? (yedeğe düşmüyor mu) */
bool font_has_glyph(uint32_t cp);

#endif
