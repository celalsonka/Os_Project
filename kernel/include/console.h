/*
 * console.h — The kernel's single output point: every character goes to both the serial
 * port and the screen.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

void console_putc(char c);

#endif
