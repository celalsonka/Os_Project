/*
 * ulib.c — Kullanıcı programlarının giriş noktası ve yazdırma yardımcıları.
 */
#include "ulib.h"

/* Çekirdek programı imajın ilk baytından başlatır (user.ld .text.entry'yi başa koyar). */
__attribute__((section(".text.entry"))) _Noreturn void _start(void);

void _start(void)
{
    exit(main());
}

void print(const char *text)
{
    size_t len = 0;
    while (text[len])
        len++;
    write(text, len);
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
