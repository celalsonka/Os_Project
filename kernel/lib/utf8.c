/*
 * utf8.c — UTF-8 encoding and decoding.
 *
 *   0xxxxxxx                              1 byte   (U+0000 - U+007F)
 *   110xxxxx 10xxxxxx                     2 bytes  (- U+07FF)
 *   1110xxxx 10xxxxxx 10xxxxxx            3 bytes  (- U+FFFF)
 *   11110xxx 10xxxxxx 10xxxxxx 10xxxxxx   4 bytes  (- U+10FFFF)
 * Source: RFC 3629. (Overlong encodings are not rejected here, for simplicity.)
 */
#include "utf8.h"

bool utf8_decode(struct utf8_decoder *d, uint8_t byte, uint32_t *out)
{
    if (d->remaining > 0) {
        if ((byte & 0xC0) == 0x80) {            /* The expected continuation byte */
            d->cp = (d->cp << 6) | (byte & 0x3F);
            if (--d->remaining > 0)
                return false;
            *out = d->cp;
            return true;
        }
        /* The sequence was cut short: drop the partial character, treat this byte as new. */
        d->remaining = 0;
    }

    if (byte < 0x80) {
        *out = byte;
        return true;
    }
    if ((byte & 0xE0) == 0xC0) {
        d->cp = byte & 0x1F;
        d->remaining = 1;
    } else if ((byte & 0xF0) == 0xE0) {
        d->cp = byte & 0x0F;
        d->remaining = 2;
    } else if ((byte & 0xF8) == 0xF0) {
        d->cp = byte & 0x07;
        d->remaining = 3;
    } else {                                    /* A continuation byte first, or invalid */
        *out = UTF8_REPLACEMENT;
        return true;
    }
    return false;
}

int utf8_encode(uint32_t cp, char out[4])
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}
