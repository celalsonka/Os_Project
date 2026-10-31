/*
 * console.c — Metin çıkışını hedeflere dağıtır.
 *
 * Şimdilik tek hedef seri port. Aşama 4'te framebuffer metin konsolu
 * buraya ikinci hedef olarak eklenecek.
 */
#include "console.h"
#include "arch.h"

void console_putc(char c)
{
    /* Seri terminaller satır başına dönmek için CR+LF bekler. */
    if (c == '\n')
        arch_serial_putc('\r');
    arch_serial_putc(c);
}

void console_write(const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++)
        console_putc(s[i]);
}
