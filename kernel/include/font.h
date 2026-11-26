/*
 * font.h — PSF bitmap fonts embedded in the kernel, and switching between them.
 *
 * PSF (PC Screen Font) is the font format of the Linux console: every character (glyph) is
 * a fixed-size bitmap; a Unicode table at the end of the file says which glyph draws which
 * character(s).
 */
#ifndef FONT_H
#define FONT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct font {
    const char *name;
    uint32_t width, height;     /* Glyph size (pixels) */
    uint32_t stride;            /* Bytes per glyph row: (width + 7) / 8 */
    uint32_t glyph_size;        /* Bytes per glyph */
    uint32_t glyph_count;
    const uint8_t *glyphs;      /* Start of the first glyph */
};

#define DEFAULT_FONT "terminus16"

/* Makes the named embedded font active; false if unknown or damaged. */
bool font_select(const char *name);
const struct font *font_current(void);

/* Name of embedded font i; NULL past the end (for listing). */
const char *font_name(size_t i);

/* Glyph of a code point in the active font; a fallback glyph (U+FFFD or '?') if missing. */
const uint8_t *font_glyph(uint32_t cp);

/* Does the font have its own glyph for the code point (no fallback)? */
bool font_has_glyph(uint32_t cp);

#endif
