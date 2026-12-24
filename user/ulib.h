/*
 * ulib.h — Small library for the user programs in user/, built with the host gcc.
 *
 * Programs reach the kernel only through a system call instruction (include/syscall.h):
 * x86_64 "int 0x80" with the number in RAX and the arguments in RDI/RSI/RDX/R10; aarch64
 * "svc #0" with the number in x8 and the arguments in x0-x3. The result comes back in RAX / x0.
 * A program starts at main(const char *arg); arg is what followed its name on the command
 * line. (Programs compiled inside the OS by cc use fs/system/libc.c instead.)
 */
#ifndef ULIB_H
#define ULIB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "syscall.h"

#if defined(__aarch64__)
static inline long syscall4(long num, long a1, long a2, long a3, long a4)
{
    register long x8 __asm__("x8") = num;
    register long x0 __asm__("x0") = a1;
    register long x1 __asm__("x1") = a2;
    register long x2 __asm__("x2") = a3;
    register long x3 __asm__("x3") = a4;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
    return x0;
}
#else
static inline long syscall4(long num, long a1, long a2, long a3, long a4)
{
    register long r10 __asm__("r10") = a4;
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "D"(a1), "S"(a2), "d"(a3), "r"(r10) : "memory");
    return ret;
}
#endif

static inline long syscall3(long num, long a1, long a2, long a3) { return syscall4(num, a1, a2, a3, 0); }

#define FAILED(r) ((unsigned long)(r) == SYS_ERROR)

_Noreturn void exit(int code);

static inline long write(const char *text, size_t len) { return syscall3(SYS_WRITE, (long)text, (long)len, 0); }
static inline void sleep(long ms) { syscall3(SYS_SLEEP, ms, 0, 0); }
static inline long uptime(void) { return syscall3(SYS_UPTIME, 0, 0, 0); }
static inline long getpid(void) { return syscall3(SYS_GETPID, 0, 0, 0); }

/* One line from the keyboard ('\0' terminated); returns its length. */
static inline long read_line(char *buf, size_t size) { return syscall3(SYS_READ, (long)buf, (long)size, 0); }

static inline long spawn(const char *name, const char *arg) { return syscall3(SYS_SPAWN, (long)name, (long)arg, 0); }
static inline long wait(long id) { return syscall3(SYS_WAIT, id, 0, 0); }

static inline long file_read(const char *name, void *buf, size_t size)
{
    return syscall3(SYS_FILE_READ, (long)name, (long)buf, (long)size);
}
static inline long file_write(const char *name, const void *data, size_t size)
{
    return syscall3(SYS_FILE_WRITE, (long)name, (long)data, (long)size);
}
static inline long file_delete(const char *name) { return syscall3(SYS_FILE_DELETE, (long)name, 0, 0); }
static inline long file_size(const char *name) { return syscall3(SYS_FILE_SIZE, (long)name, 0, 0); }

/* Reads at most size bytes (256 KiB per call) starting at byte offset; 0 at the end of the file. */
static inline long file_read_at(const char *name, void *buf, size_t size, size_t offset)
{
    return syscall4(SYS_FILE_READ_AT, (long)name, (long)buf, (long)size, (long)offset);
}

/* The next key press or release: KEY_EVENT_PRESSED | key number, or 0 if none. The first call
 * turns line input off: from then on every key arrives here. */
static inline long key_event(void) { return syscall3(SYS_KEY_EVENT, 0, 0, 0); }

/* The next key: a Unicode character, '\n', '\b', '\t', Esc (0x1B), Ctrl+letter (1-26) or a
 * KEY_NAV_* key. Waits for it if wait is true, otherwise returns 0 when there is none. From the
 * first call on Ctrl+C no longer stops the program: it arrives as key 3. */
static inline long read_key(bool wait) { return syscall3(SYS_READ_KEY, wait, 0, 0); }

/* Shows a width x height image of 0xRRGGBB pixels, enlarged to fill the screen. */
static inline long draw(const uint32_t *pixels, size_t width, size_t height)
{
    return syscall3(SYS_DRAW, (long)pixels, (long)width, (long)height);
}

void print(const char *text);
void print_number(long n);
bool parse_number(const char *s, long *out);    /* Decimal, e.g. "-12" */

/* gcc may call these four by itself (e.g. for struct copies), so they must exist. */
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *dest, int value, size_t n);
void *memmove(void *dest, const void *src, size_t n);

int main(const char *arg);

#endif
