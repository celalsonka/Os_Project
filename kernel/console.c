/*
 * console.c — Sends output to the serial port and to the screen console.
 */
#include "console.h"

#include "arch.h"
#include "fbcon.h"

void console_putc(char c)
{
    if (c == '\n')
        arch_serial_putc('\r');     /* Terminals expect "\r\n" for a new line */
    arch_serial_putc(c);
    fbcon_putc(c);
}
