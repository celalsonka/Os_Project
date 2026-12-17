/*
 * libc.c — The small C library DOOM runs on: memory, files, formatted text, strings.
 *
 * Only the functions DOOM calls are here (found by linking it). Like every program it reaches
 * the kernel through user/ulib.h; memcpy, memset, memmove, strlen, strcmp and exit come from
 * user/ulib.c. Files: the kernel reads a file from any position (file_read_at) but writes
 * files whole, so a file open for reading keeps only its position, and a file open for
 * writing collects its bytes in memory and is written when it is closed.
 */
#include "ulib.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_IO     (256 * 1024)         /* The kernel moves at most this much per call */
#define NAME_SIZE  13                   /* An 8.3 name: "12345678.123" and '\0' */

int errno;

/* ---------------- Memory ----------------
 * First fit over a fixed arena in .bss (programs get no memory after they start). Every
 * block starts with a header; neighbouring free blocks are merged while searching. */

#define ARENA_SIZE (16 * 1024 * 1024)   /* DOOM takes 6 MiB for its own allocator (zone) */
#define ALIGN      16                   /* Enough for any C type */

struct block {
    size_t size;                        /* Usable bytes after the header */
    struct block *next;                 /* The next block in memory, NULL for the last */
    bool free;
} __attribute__((aligned(ALIGN)));

static uint8_t arena[ARENA_SIZE] __attribute__((aligned(ALIGN)));
static struct block *first;

void *malloc(size_t size)
{
    if (!first) {
        first = (struct block *)arena;
        *first = (struct block){ ARENA_SIZE - sizeof(struct block), NULL, true };
    }
    if (size > ARENA_SIZE)              /* Also keeps the rounding below from wrapping to 0 */
        return NULL;
    size = (size + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    for (struct block *b = first; b; b = b->next) {
        if (!b->free)
            continue;
        while (b->next && b->next->free) {     /* Merge the free blocks that follow */
            b->size += sizeof(struct block) + b->next->size;
            b->next = b->next->next;
        }
        if (b->size < size)
            continue;
        if (b->size >= size + sizeof(struct block) + ALIGN) {  /* Split off the rest */
            struct block *rest = (struct block *)((uint8_t *)(b + 1) + size);
            *rest = (struct block){ b->size - size - sizeof(struct block), b->next, true };
            b->size = size;
            b->next = rest;
        }
        b->free = false;
        return b + 1;
    }
    return NULL;
}

void free(void *p)
{
    if (p)
        ((struct block *)p - 1)->free = true;
}

void *calloc(size_t count, size_t size)
{
    if (size && count > (size_t)-1 / size)
        return NULL;
    void *p = malloc(count * size);
    if (p)
        memset(p, 0, count * size);
    return p;
}

void *realloc(void *p, size_t size)
{
    if (!p)
        return malloc(size);
    struct block *b = (struct block *)p - 1;
    if (size <= b->size)
        return p;
    void *q = malloc(size);
    if (q) {
        memcpy(q, p, b->size);
        free(p);
    }
    return q;
}

/* ---------------- Numbers and strings ---------------- */

int abs(int n)
{
    return n < 0 ? -n : n;
}

/* Base 0 means: "0x" prefix = 16, leading 0 = 8, otherwise 10 (as in C source).
 * *end = after the number, or start if there are no digits (as strtol does). */
static long parse_long(const char *start, const char **end, int base)
{
    const char *s = start;
    while (isspace(*s))
        s++;
    bool negative = *s == '-';
    if (*s == '-' || *s == '+')
        s++;
    if ((base == 0 || base == 16) && s[0] == '0' && (s[1] | 0x20) == 'x' && isxdigit(s[2])) {
        s += 2;
        base = 16;
    } else if (base == 0) {
        base = *s == '0' ? 8 : 10;
    }
    long value = 0;
    const char *digits = s;
    for (;; s++) {
        int digit = isdigit(*s) ? *s - '0' : isalpha(*s) ? tolower(*s) - 'a' + 10 : base;
        if (digit >= base)
            break;
        value = value * base + digit;
    }
    *end = s == digits ? start : s;
    return negative ? -value : value;
}

int atoi(const char *s)
{
    const char *end;
    return (int)parse_long(s, &end, 10);
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n > 0; a++, b++, n--)
        if (*a != *b || !*a)
            return (unsigned char)*a - (unsigned char)*b;
    return 0;
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    for (; n > 0; a++, b++, n--)
        if (tolower(*a) != tolower(*b) || !*a)
            return tolower(*a) - tolower(*b);
    return 0;
}

int strcasecmp(const char *a, const char *b)
{
    return strncasecmp(a, b, (size_t)-1);
}

char *strncpy(char *dest, const char *src, size_t n)
{
    size_t i = 0;
    for (; i < n && src[i]; i++)
        dest[i] = src[i];
    for (; i < n; i++)                  /* C pads the rest with zeros */
        dest[i] = '\0';
    return dest;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return NULL;
    }
}

char *strrchr(const char *s, int c)
{
    const char *found = NULL;
    for (;; s++) {
        if (*s == (char)c)
            found = s;
        if (!*s)
            return (char *)found;
    }
}

char *strstr(const char *s, const char *part)
{
    size_t n = strlen(part);
    for (; *s; s++)
        if (strncmp(s, part, n) == 0)
            return (char *)s;
    return n == 0 ? (char *)s : NULL;
}

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *copy = malloc(n);
    if (copy)
        memcpy(copy, s, n);
    return copy;
}

/* Reads numbers only: DOOM uses "%d", "%i", "%x" and "%o" (with literal text and spaces). */
int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int done = 0;
    while (*fmt) {
        if (isspace(*fmt)) {            /* A space in the format skips any spaces */
            while (isspace(*s))
                s++;
            fmt++;
            continue;
        }
        if (*fmt != '%') {              /* Other text must match exactly */
            if (*s != *fmt)
                break;
            s++;
            fmt++;
            continue;
        }
        int base = fmt[1] == 'd' ? 10 : fmt[1] == 'x' ? 16 : fmt[1] == 'o' ? 8 : fmt[1] == 'i' ? 0 : -1;
        const char *end;
        long value = base < 0 ? 0 : parse_long(s, &end, base);
        if (base < 0 || end == s)
            break;
        *va_arg(ap, int *) = (int)value;
        done++;
        s = end;
        fmt += 2;
    }
    va_end(ap);
    return done;
}

/* ---------------- Formatted text ----------------
 * printf conversions d i u x X o c s p %, with the flags '-' and '0', a width and a precision
 * (also given as '*'; a negative '*' width means '-'), and the length modifiers h, l, ll and z.
 * No floating point. */

struct output {
    char *buf;
    size_t size;                        /* Room in buf, including the final '\0' */
    size_t count;                       /* Characters produced (may exceed size) */
};

static void put(struct output *o, char c)
{
    if (o->count + 1 < o->size)
        o->buf[o->count] = c;
    o->count++;
}

static void put_repeat(struct output *o, char c, int n)
{
    for (; n > 0; n--)
        put(o, c);
}

/* digits: the number without sign; precision: least number of digits (-1 = not given). */
static void put_number(struct output *o, unsigned long value, unsigned base, bool upper,
                       bool negative, bool left, bool zero, int width, int precision)
{
    char digits[24];
    int n = 0;
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do {
        digits[n++] = set[value % base];
        value /= base;
    } while (value);
    if (precision == 0 && n == 1 && digits[0] == '0')   /* "%.0d" of 0 prints nothing */
        n = 0;
    int length = (precision > n ? precision : n) + negative;
    if (!left && !(zero && precision < 0))
        put_repeat(o, ' ', width - length);
    if (negative)
        put(o, '-');
    if (!left && zero && precision < 0)
        put_repeat(o, '0', width - length);
    put_repeat(o, '0', precision - n);
    while (n > 0)
        put(o, digits[--n]);
    if (left)
        put_repeat(o, ' ', width - length);
}

int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    struct output o = { buf, size, 0 };
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            put(&o, *fmt);
            continue;
        }
        bool left = false, zero = false;
        for (fmt++; *fmt == '-' || *fmt == '0'; fmt++) {
            left |= *fmt == '-';
            zero |= *fmt == '0';
        }
        int width = 0, precision = -1;
        if (*fmt == '*') {
            width = va_arg(ap, int);
            fmt++;
            if (width < 0) {
                left = true;
                width = -width;
            }
        }
        for (; isdigit(*fmt); fmt++)
            width = width * 10 + *fmt - '0';
        if (*fmt == '.') {
            precision = 0;
            if (*++fmt == '*') {
                precision = va_arg(ap, int);
                fmt++;
            }
            for (; isdigit(*fmt); fmt++)
                precision = precision * 10 + *fmt - '0';
        }
        int longs = 0;                  /* 0 = int, 1 = long, 2 = long long (h is int too) */
        for (; *fmt == 'h' || *fmt == 'l' || *fmt == 'z'; fmt++)
            longs += *fmt == 'l' ? 1 : *fmt == 'z' ? 2 : 0;

        switch (*fmt) {
        case 'd':
        case 'i': {
            long v = longs ? va_arg(ap, long) : va_arg(ap, int);
            put_number(&o, v < 0 ? -(unsigned long)v : (unsigned long)v, 10, false, v < 0,
                       left, zero, width, precision);
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            unsigned long v = longs ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
            unsigned base = *fmt == 'u' ? 10 : *fmt == 'o' ? 8 : 16;
            put_number(&o, v, base, *fmt == 'X', false, left, zero, width, precision);
            break;
        }
        case 'p':
            put(&o, '0');
            put(&o, 'x');
            put_number(&o, (unsigned long)va_arg(ap, void *), 16, false, false, left, zero, width, -1);
            break;
        case 'c':
            put_repeat(&o, ' ', left ? 0 : width - 1);
            put(&o, (char)va_arg(ap, int));
            put_repeat(&o, ' ', left ? width - 1 : 0);
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            int n = 0;
            while ((precision < 0 || n < precision) && s[n])   /* "%.8s": a lump name has no '\0' */
                n++;
            put_repeat(&o, ' ', left ? 0 : width - n);
            for (int i = 0; i < n; i++)
                put(&o, s[i]);
            put_repeat(&o, ' ', left ? width - n : 0);
            break;
        }
        case '%':
            put(&o, '%');
            break;
        default:                        /* Unknown: print it as it is */
            put(&o, '%');
            if (!*fmt)
                fmt--;
            else
                put(&o, *fmt);
        }
    }
    if (size)
        buf[o.count < size ? o.count : size - 1] = '\0';
    return (int)o.count;
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

/* ---------------- Files ---------------- */

struct file {
    char name[NAME_SIZE];
    bool console;                       /* stdout/stderr: written to the screen */
    bool writing;
    size_t size, pos;
    uint8_t *data;                      /* Writing only: the bytes so far */
};

static struct file console = { .console = true };
FILE *stdout = &console, *stderr = &console;

/* The file system has only its root directory: "./doom1.wad" and "doom1.wad" are the same. */
static bool file_name(const char *path, char name[NAME_SIZE])
{
    const char *slash = strrchr(path, '/');
    const char *base = slash ? slash + 1 : path;
    if (strlen(base) >= NAME_SIZE || !*base)
        return false;
    memcpy(name, base, strlen(base) + 1);
    return true;
}

FILE *fopen(const char *path, const char *mode)
{
    struct file *f = calloc(1, sizeof(*f));
    if (!f)
        return NULL;
    long size = 0;
    f->writing = mode[0] == 'w';
    if (!file_name(path, f->name) || (mode[0] != 'r' && !f->writing) ||
        (!f->writing && FAILED(size = file_size(f->name)))) {
        free(f);
        errno = ENOENT;
        return NULL;
    }
    f->size = f->writing ? 0 : (size_t)size;
    return f;
}

int fclose(FILE *f)
{
    int result = 0;
    if (f->console)
        return 0;
    if (f->writing && FAILED(file_write(f->name, f->data, f->size)))
        result = EOF;
    free(f->data);
    free(f);
    return result;
}

size_t fread(void *buf, size_t size, size_t count, FILE *f)
{
    if (f->console || f->writing || size == 0)
        return 0;
    size_t left = f->size - f->pos;
    if (count > left / size)
        count = left / size;
    size_t want = count * size, done = 0;
    while (done < want) {               /* In pieces: one call moves at most MAX_IO bytes */
        size_t part = want - done < MAX_IO ? want - done : MAX_IO;
        long n = file_read_at(f->name, (uint8_t *)buf + done, part, f->pos + done);
        if (FAILED(n) || n == 0)
            break;
        done += (size_t)n;
    }
    f->pos += done;
    return done / size;
}

size_t fwrite(const void *buf, size_t size, size_t count, FILE *f)
{
    size_t n = size * count;
    if (f->console) {
        write(buf, n);
        return count;
    }
    if (!f->writing)
        return 0;
    if (f->pos + n > f->size) {         /* Grow the buffer */
        uint8_t *data = realloc(f->data, f->pos + n);
        if (!data)
            return 0;
        f->data = data;
        f->size = f->pos + n;
    }
    memcpy(f->data + f->pos, buf, n);
    f->pos += n;
    return count;
}

int fseek(FILE *f, long offset, int whence)
{
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long)f->pos : (long)f->size;
    if (f->console || base + offset < 0 || (size_t)(base + offset) > f->size)
        return -1;
    f->pos = (size_t)(base + offset);
    return 0;
}

long ftell(FILE *f)
{
    return (long)f->pos;
}

int fflush(FILE *f)
{
    (void)f;                            /* Nothing is buffered on the way to the screen */
    return 0;
}

int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char small[256];
    va_list again;
    va_copy(again, ap);
    int n = vsnprintf(small, sizeof(small), fmt, ap);
    char *text = (size_t)n < sizeof(small) ? small : malloc((size_t)n + 1);
    if (text != small && text)
        vsnprintf(text, (size_t)n + 1, fmt, again);
    va_end(again);
    if (!text)
        return EOF;
    fwrite(text, 1, (size_t)n, f);
    if (text != small)
        free(text);
    return n;
}

int fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vfprintf(f, fmt, ap);
    va_end(ap);
    return n;
}

int printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vfprintf(stdout, fmt, ap);
    va_end(ap);
    return n;
}

int putchar(int c)
{
    char ch = (char)c;
    write(&ch, 1);
    return c;
}

int puts(const char *s)
{
    write(s, strlen(s));
    write("\n", 1);
    return 0;
}

int remove(const char *path)
{
    char name[NAME_SIZE];
    return file_name(path, name) && !FAILED(file_delete(name)) ? 0 : -1;
}

/* There is no rename in the kernel: copy, then delete (savegames are written this way). */
int rename(const char *from, const char *to)
{
    FILE *in = fopen(from, "r"), *out = in ? fopen(to, "w") : NULL;
    bool ok = in && out && fseek(out, 0, SEEK_SET) == 0;
    if (ok && in->size > 0) {
        out->data = malloc(in->size);
        ok = out->data && fread(out->data, 1, in->size, in) == in->size;
        out->size = out->pos = ok ? in->size : 0;
    }
    if (in)
        fclose(in);
    if (out && fclose(out) != 0)
        ok = false;
    return ok && remove(from) == 0 ? 0 : -1;
}

int mkdir(const char *path, int mode)
{
    (void)path;
    (void)mode;
    return -1;                          /* Only the root directory exists */
}

int system(const char *command)
{
    (void)command;
    return -1;                          /* There is no shell to run commands */
}
