/*
 * string.c — Bellek fonksiyonları (libc yok, kendimiz yazıyoruz).
 *
 * gcc, -ffreestanding modunda bile memset/memcpy/memmove/memcmp'in var
 * olduğunu varsayar: struct kopyalama veya büyük diziyi sıfırlama gibi
 * işlemleri bu fonksiyonlara çağrıya dönüştürebilir. Bu yüzden kernel'de
 * bunlar her zaman bulunmalıdır.
 * (Makefile'daki -fno-tree-loop-distribute-patterns, gcc'nin aşağıdaki
 * döngüleri tekrar memset/memcpy çağrısına çevirip sonsuz özyineleme
 * yaratmasını engeller.)
 */
#include <stddef.h>
#include <stdint.h>

void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    while (n--)
        *d++ = (uint8_t)c;
    return dst;
}

void *memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

/* memmove: kaynak ve hedef çakışabilir. Hedef kaynağın ilerisindeyse
 * sondan başa kopyalamak gerekir, yoksa kaynak okunmadan ezilir. */
void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n--)
            *--d = *--s;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *p = a, *q = b;
    for (; n--; p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
