/*
 * string.c — Bellek ve metin fonksiyonları (libc yerine).
 * Basit bayt döngüleri: hızdan çok okunabilirlik. Makefile'daki
 * -fno-tree-loop-distribute-patterns, gcc'nin memset döngüsünü "memset çağrısına"
 * çevirip kendini sonsuza dek çağırmasını engeller.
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

/* Bölgeler çakışabilir: hedef kaynağın ilerisindeyse sondan başa kopyala. */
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
