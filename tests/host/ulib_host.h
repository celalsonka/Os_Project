/*
 * ulib_host.h — Lets user/cc.c run on the build machine (Linux) for testing.
 *
 * Passed with "gcc -include": it defines ULIB_H so user/ulib.h is skipped, and provides the
 * few functions cc uses on top of the host C library. Not part of the OS.
 */
#ifndef ULIB_H
#define ULIB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SYS_ERROR ((unsigned long)-1)
#define FAILED(r) ((unsigned long)(r) == SYS_ERROR)

static inline void print(const char *text) { fputs(text, stdout); }
static inline void print_number(long n) { printf("%ld", n); }

static inline long file_read(const char *name, void *buf, size_t size)
{
    FILE *f = fopen(name, "rb");
    if (!f)
        return -1;
    long n = (long)fread(buf, 1, size, f);
    fclose(f);
    return n;
}

static inline long file_write(const char *name, const void *data, size_t size)
{
    FILE *f = fopen(name, "wb");
    if (!f)
        return -1;
    size_t n = fwrite(data, 1, size, f);
    fclose(f);
    return n == size ? 0 : -1;
}

static inline long spawn(const char *name, const char *arg) { (void)name; (void)arg; return -1; }
static inline long wait(long id) { (void)id; return -1; }

#define main cc_main                    /* tests/host/run.c provides the real main */
int cc_main(const char *arg);

#endif
