/*
 * ulib.c — Entry point and helpers of user programs built with the host gcc.
 */
#include "ulib.h"

/* The kernel starts a program right after its header (user.ld puts .text.entry first);
 * the address of the argument string arrives in RDI, i.e. as _start's first parameter. */
__attribute__((section(".text.entry"))) _Noreturn void _start(const char *arg);

void _start(const char *arg)
{
    exit(main(arg));
}

/* A function rather than inline in ulib.h, so that it matches the declaration in the C
 * library's stdlib.h (DOOM, user/doom/port). */
void exit(int code)
{
    syscall3(SYS_EXIT, code, 0, 0);
    __builtin_unreachable();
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
    return (unsigned char)*a - (unsigned char)*b;
}

void *memcpy(void *dest, const void *src, size_t n)
{
    return memmove(dest, src, n);
}

void *memmove(void *dest, const void *src, size_t n)
{
    unsigned char *d = dest;
    const unsigned char *s = src;
    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else {
        while (n--)
            d[n] = s[n];
    }
    return dest;
}

void *memset(void *dest, int value, size_t n)
{
    unsigned char *d = dest;
    while (n--)
        *d++ = (unsigned char)value;
    return dest;
}

void print(const char *text)
{
    write(text, strlen(text));
}

void print_number(long n)
{
    char buf[21];
    int i = sizeof(buf);
    unsigned long v = n < 0 ? 0 - (unsigned long)n : (unsigned long)n;
    buf[--i] = '\0';
    do {
        buf[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    if (n < 0)
        buf[--i] = '-';
    print(buf + i);
}

bool parse_number(const char *s, long *out)
{
    bool negative = *s == '-';
    long value = 0;
    if (negative)
        s++;
    if (*s == '\0')
        return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return false;
        value = value * 10 + (*s - '0');
    }
    *out = negative ? -value : value;
    return true;
}
