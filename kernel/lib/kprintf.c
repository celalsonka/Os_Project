/*
 * kprintf.c — Formatted printing (a small subset of printf).
 *
 * One formatter (format) serves two outputs: the console (kprintf) and a memory buffer
 * (ksnprintf); the output is chosen with a function pointer. The variable arguments are
 * read with <stdarg.h>'s va_list (part of the compiler, not of a C library).
 */
#include "kprintf.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include "arch.h"
#include "console.h"
#include "string.h"

struct output {
    void (*put)(struct output *o, char c);
    char *buf;          /* ksnprintf only: target buffer and its size */
    size_t size;
    size_t count;       /* Characters produced so far */
};

/* Parsed options of one conversion (as in "%-08lx") */
struct spec {
    bool left;          /* '-' */
    bool zero;          /* '0' */
    int width;
};

enum length { LEN_INT, LEN_LONG, LEN_LONG_LONG, LEN_SIZE };

static void emit(struct output *o, char c)
{
    o->put(o, c);
    o->count++;
}

static void emit_repeat(struct output *o, char c, int n)
{
    while (n-- > 0)
        emit(o, c);
}

/* Writes text padded with spaces to the width. The width counts characters:
 * UTF-8 continuation bytes (10xxxxxx) do not start a new character. */
static void emit_string(struct output *o, const char *s, size_t bytes, const struct spec *sp)
{
    int chars = 0;
    for (size_t i = 0; i < bytes; i++)
        chars += ((uint8_t)s[i] & 0xC0) != 0x80;

    if (!sp->left)
        emit_repeat(o, ' ', sp->width - chars);
    for (size_t i = 0; i < bytes; i++)
        emit(o, s[i]);
    if (sp->left)
        emit_repeat(o, ' ', sp->width - chars);
}

static void emit_number(struct output *o, uint64_t value, unsigned base, bool upper,
                        bool negative, const struct spec *sp)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[20];                       /* 2^64 onluk tabanda 20 basamak */
    int n = 0;
    do {
        tmp[n++] = digits[value % base];
        value /= base;
    } while (value);

    int pad = sp->width - n - negative;
    if (!sp->left && !sp->zero)
        emit_repeat(o, ' ', pad);
    if (negative)
        emit(o, '-');
    if (!sp->left && sp->zero)          /* Zeros go after the sign: -0042 */
        emit_repeat(o, '0', pad);
    while (n)
        emit(o, tmp[--n]);
    if (sp->left)
        emit_repeat(o, ' ', pad);
}

static int64_t signed_arg(va_list *ap, enum length len)
{
    switch (len) {
    case LEN_LONG:      return va_arg(*ap, long);
    case LEN_LONG_LONG: return va_arg(*ap, long long);
    case LEN_SIZE:      return (int64_t)va_arg(*ap, size_t);
    default:            return va_arg(*ap, int);
    }
}

static uint64_t unsigned_arg(va_list *ap, enum length len)
{
    switch (len) {
    case LEN_LONG:      return va_arg(*ap, unsigned long);
    case LEN_LONG_LONG: return va_arg(*ap, unsigned long long);
    case LEN_SIZE:      return va_arg(*ap, size_t);
    default:            return va_arg(*ap, unsigned int);
    }
}

/* Handles one conversion (what follows a '%'); returns where it ends. */
static const char *format_one(struct output *o, const char *f, va_list *ap)
{
    struct spec sp = { 0 };
    for (;; f++) {
        if (*f == '-')
            sp.left = true;
        else if (*f == '0')
            sp.zero = true;
        else
            break;
    }
    while (*f >= '0' && *f <= '9')
        sp.width = sp.width * 10 + (*f++ - '0');

    enum length len = LEN_INT;
    if (*f == 'z') {
        len = LEN_SIZE;
        f++;
    } else if (*f == 'l') {
        len = LEN_LONG;
        if (*++f == 'l') {
            len = LEN_LONG_LONG;
            f++;
        }
    }

    switch (*f) {
    case 'd':
    case 'i': {
        int64_t v = signed_arg(ap, len);
        /* 0-(uint64_t)v instead of -v: no overflow for the most negative number */
        emit_number(o, v < 0 ? 0 - (uint64_t)v : (uint64_t)v, 10, false, v < 0, &sp);
        break;
    }
    case 'u': emit_number(o, unsigned_arg(ap, len), 10, false, false, &sp); break;
    case 'x': emit_number(o, unsigned_arg(ap, len), 16, false, false, &sp); break;
    case 'X': emit_number(o, unsigned_arg(ap, len), 16, true, false, &sp); break;
    case 'p': {
        struct spec ptr = { .zero = true, .width = 16 };
        emit(o, '0');
        emit(o, 'x');
        emit_number(o, (uintptr_t)va_arg(*ap, void *), 16, false, false, &ptr);
        break;
    }
    case 'c': {
        char c = (char)va_arg(*ap, int);
        emit_string(o, &c, 1, &sp);
        break;
    }
    case 's': {
        const char *s = va_arg(*ap, const char *);
        if (!s)
            s = "(null)";
        emit_string(o, s, strlen(s), &sp);
        break;
    }
    case '%': emit(o, '%'); break;
    case '\0': return f - 1;            /* The text ended with '%': stop the loop */
    default:                            /* Unknown conversion: print it as it is */
        emit(o, '%');
        emit(o, *f);
    }
    return f;
}

static void format(struct output *o, const char *fmt, va_list ap)
{
    va_list args;
    va_copy(args, ap);                  /* So that helpers can take it by pointer */
    for (const char *f = fmt; *f; f++) {
        if (*f == '%')
            f = format_one(o, f + 1, &args);
        else
            emit(o, *f);
    }
    va_end(args);
}

static void put_console(struct output *o, char c)
{
    (void)o;
    console_putc(c);
}

static void put_buffer(struct output *o, char c)
{
    if (o->count + 1 < o->size)         /* Leave room for the terminating '\0' */
        o->buf[o->count] = c;
}

/* Printed with interrupts disabled: no other task can interleave its lines, and the
 * console's shared state (cursor, UTF-8 decoder) is never left half-updated. */
int kvprintf(const char *fmt, va_list ap)
{
    struct output o = { .put = put_console };
    uint64_t irq = arch_irq_save();
    format(&o, fmt, ap);
    arch_irq_restore(irq);
    return (int)o.count;
}

int kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(fmt, ap);
    va_end(ap);
    return n;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
    struct output o = { .put = put_buffer, .buf = buf, .size = size };
    va_list ap;
    va_start(ap, fmt);
    format(&o, fmt, ap);
    va_end(ap);
    if (size)
        buf[o.count < size ? o.count : size - 1] = '\0';
    return (int)o.count;
}
