/*
 * ulib.h — Kullanıcı programlarının küçük kütüphanesi: sistem çağrıları ve yardımcılar.
 *
 * Programlar çekirdeğe yalnızca "int 0x80" ile ulaşır (include/syscall.h). Bu fonksiyonlar
 * numarayı RAX'a, argümanları RDI/RSI/RDX'e koyup kesmeyi tetikler. Program
 * main(const char *arg) ile başlar; arg, komut satırında adından sonra yazılanlardır.
 */
#ifndef ULIB_H
#define ULIB_H

#include <stdbool.h>
#include <stddef.h>

#include "syscall.h"

static inline long syscall3(long num, long a1, long a2, long a3)
{
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "D"(a1), "S"(a2), "d"(a3) : "memory");
    return ret;
}

#define FAILED(r) ((unsigned long)(r) == SYS_ERROR)

static inline _Noreturn void exit(int code)
{
    syscall3(SYS_EXIT, code, 0, 0);
    __builtin_unreachable();
}

static inline long write(const char *text, size_t len) { return syscall3(SYS_WRITE, (long)text, (long)len, 0); }
static inline void sleep(long ms) { syscall3(SYS_SLEEP, ms, 0, 0); }
static inline long uptime(void) { return syscall3(SYS_UPTIME, 0, 0, 0); }
static inline long getpid(void) { return syscall3(SYS_GETPID, 0, 0, 0); }

/* Klavyeden bir satır ('\0' ile sonlanır); uzunluğu döndürür. */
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

void print(const char *text);
void print_number(long n);
bool parse_number(const char *s, long *out);    /* "-12" gibi ondalık tam sayı */

/* gcc yapı kopyalamaları için bu dördünü kendiliğinden çağırabilir: tanımlı olmalılar. */
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *dest, int value, size_t n);
void *memmove(void *dest, const void *src, size_t n);

int main(const char *arg);

#endif
