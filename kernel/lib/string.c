/*
 * string.c — Memory and string functions (instead of the C library).
 * Plain byte loops: readability over speed. The Makefile's
 * -fno-tree-loop-distribute-patterns keeps gcc from turning the memset loop into a call to
 * memset, which would then call itself forever.
 */
#include "string.h"

#include <stdint.h>

void *memset(void *dest, int value, size_t n)
{
    uint8_t *d = dest;
    while (n--)
        *d++ = (uint8_t)value;
    return dest;
}

void *memcpy(void *dest, const void *src, size_t n)
{
    uint8_t *d = dest;
    const uint8_t *s = src;
    while (n--)
        *d++ = *s++;
    return dest;
}

/* The regions may overlap: if the destination is above the source, copy backwards. */
void *memmove(void *dest, const void *src, size_t n)
{
    uint8_t *d = dest;
    const uint8_t *s = src;
    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else {
        while (n--)
            d[n] = s[n];
    }
    return dest;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (size_t i = 0; i < n; i++) {
        if (x[i] != y[i])
            return x[i] - y[i];
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (uint8_t)*a - (uint8_t)*b;
}
