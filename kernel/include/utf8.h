/*
 * utf8.h — UTF-8 encoding and decoding.
 *
 * UTF-8 encodes Unicode code points in 1-4 bytes: ASCII is one byte, letters like 'ğ'
 * (U+011F) are two. Our sources and the serial port use UTF-8; the screen draws one glyph
 * from the font for each code point.
 */
#ifndef UTF8_H
#define UTF8_H

#include <stdbool.h>
#include <stdint.h>

#define UTF8_REPLACEMENT 0xFFFD /* "�", used instead of a broken byte sequence */

/* Byte-by-byte decoder: kprintf produces characters one at a time, so state is kept. */
struct utf8_decoder {
    uint32_t cp;        /* Code point being assembled */
    int remaining;      /* Continuation bytes still expected */
};

/* Feeds one byte; when a code point is complete, stores it in *out and returns true. */
bool utf8_decode(struct utf8_decoder *d, uint8_t byte, uint32_t *out);

/* Encodes a code point into out (at most 4 bytes) and returns the number of bytes. */
int utf8_encode(uint32_t cp, char out[4]);

#endif
