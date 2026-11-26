/*
 * console.c — Çıkışı seri porta ve ekran konsoluna dağıtır.
 */
#include "console.h"

#include "arch.h"
#include "fbcon.h"

void console_putc(char c)
{
    if (c == '\n')
        arch_serial_putc('\r');     /* Terminaller satır başı için "\r\n" bekler */
    arch_serial_putc(c);
    fbcon_putc(c);
}
