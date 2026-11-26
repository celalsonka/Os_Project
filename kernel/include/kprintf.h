/*
 * kprintf.h — The kernel's printf.
 *
 * Supported format: %[-0][width][l|ll|z](d i u x X c s p %)
 *   -  left-align     0  pad numbers with zeros     %p = "0x" + 16 hex digits
 * For %s the width counts characters (code points), not bytes, so UTF-8 text aligns too.
 * Thanks to the format(printf) attribute gcc checks the argument types at compile time.
 */
#ifndef KPRINTF_H
#define KPRINTF_H

#include <stdarg.h>
#include <stddef.h>

/* Writes to the console (serial port + screen); returns the number of characters. */
int kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int kvprintf(const char *fmt, va_list ap) __attribute__((format(printf, 1, 0)));

/* Writes at most size-1 characters to buf and terminates it; returns the full length. */
int ksnprintf(char *buf, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif
