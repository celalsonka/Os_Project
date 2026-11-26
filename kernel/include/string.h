/*
 * string.h — libc'nin bellek/metin fonksiyonlarının kendi küçük sürümleri.
 * gcc, freestanding modda bile memcpy/memset/memmove/memcmp çağrısı üretebilir;
 * bu yüzden bu dördü bu adlarla var olmak zorunda.
 */
#ifndef STRING_H
#define STRING_H

#include <stddef.h>

void *memset(void *dest, int value, size_t n);
void *memcpy(void *dest, const void *src, size_t n);
void *memmove(void *dest, const void *src, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);

#endif
