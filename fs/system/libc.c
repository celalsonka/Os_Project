/*
 * libc.c — The C library of programs compiled inside the OS by cc.
 *
 * cc compiles this file in front of every program, so these functions can simply be called.
 * Everything is built on __syscall(number, a, b, c), which cc turns into "int 0x80"
 * (numbers: include/syscall.h). In this C, int is 64 bits wide.
 * printf reads its extra arguments straight from the stack: cc pushes arguments right to
 * left, so the one after fmt is in the next 8-byte slot above it.
 */

int exit(int code) { return __syscall(0, code, 0, 0); }
int write(char *text, int length) { return __syscall(1, text, length, 0); }
int sleep(int ms) { return __syscall(2, ms, 0, 0); }
int uptime() { return __syscall(3, 0, 0, 0); }
int getpid() { return __syscall(4, 0, 0, 0); }
int readline(char *buffer, int size) { return __syscall(5, buffer, size, 0); }
int spawn(char *name, char *arg) { return __syscall(6, name, arg, 0); }
int wait(int id) { return __syscall(7, id, 0, 0); }
int readfile(char *name, char *buffer, int size) { return __syscall(8, name, buffer, size); }
int writefile(char *name, char *data, int size) { return __syscall(9, name, data, size); }
int removefile(char *name) { return __syscall(10, name, 0, 0); }

int strlen(char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

int strcmp(char *a, char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a - *b;
}

char *strcpy(char *dest, char *src)
{
    int i = 0;
    while ((dest[i] = src[i]))
        i++;
    return dest;
}

int atoi(char *s)
{
    int sign = 1, n = 0;
    if (*s == '-') {
        sign = -1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        n = n * 10 + *s++ - '0';
    return sign * n;
}

int putchar(int c)
{
    char b[1];
    b[0] = c;
    write(b, 1);
    return c;
}

int puts(char *s)
{
    write(s, strlen(s));
    write("\n", 1);
    return 0;
}

/* A simple "bump" allocator: memory is handed out from a fixed array and never reused. */
char __heap[262144];
int __heap_used;

void *malloc(int size)
{
    size = (size + 7) & ~7;
    if (__heap_used + size > sizeof(__heap))
        return 0;
    __heap_used += size;
    return __heap + __heap_used - size;
}

void free(void *p) { }

/* Writes n in the given base into out (right-aligned in width, padded with pad);
 * returns the number of characters written. */
int __format_number(char *out, int n, int base, int width, int pad)
{
    char digits[24];
    int count = 0, negative = n < 0, length = 0;
    if (negative)
        n = -n;
    do {
        digits[count++] = "0123456789abcdef"[n % base];
        n = n / base;
    } while (n);
    if (negative)
        digits[count++] = '-';
    while (width-- > count)
        out[length++] = pad;
    while (count)
        out[length++] = digits[--count];
    return length;
}

/* printf with %d %x %c %s %% and an optional width, e.g. %5d or %08x. */
int printf(char *fmt, ...)
{
    int *arg = &fmt;
    char out[512];
    int n = 0;
    arg++;                                      /* The first argument after fmt */
    while (*fmt && n < 400) {
        if (*fmt != '%') {
            out[n++] = *fmt++;
            continue;
        }
        fmt++;
        int pad = ' ', width = 0;
        if (*fmt == '0')
            pad = '0';
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + *fmt++ - '0';
        char c = *fmt++;
        if (c == 'd' || c == 'i')
            n += __format_number(out + n, *arg++, 10, width, pad);
        else if (c == 'x')
            n += __format_number(out + n, *arg++, 16, width, pad);
        else if (c == 'c')
            out[n++] = *arg++;
        else if (c == 's') {
            char *s = *arg++;
            while (*s && n < 500)
                out[n++] = *s++;
        } else
            out[n++] = c;                       /* %% and unknown conversions */
    }
    write(out, n);
    return n;
}
