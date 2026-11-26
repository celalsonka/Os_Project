/*
 * string.h — Our own versions of the C library's memory and string functions.
 * gcc may emit calls to memcpy/memset/memmove/memcmp even in freestanding mode, so these
 * four must exist under exactly these names.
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
