/*
 * ulib.h — Kullanıcı programlarının küçük kütüphanesi: sistem çağrıları ve yazdırma.
 *
 * Programlar çekirdeğe yalnızca "int 0x80" ile ulaşır (include/syscall.h). Bu fonksiyonlar
 * numarayı RAX'a, argümanları RDI/RSI/RDX'e koyup kesmeyi tetikler.
 */
#ifndef ULIB_H
#define ULIB_H

#include <stddef.h>

#include "syscall.h"

static inline long syscall3(long num, long a1, long a2, long a3)
{
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "D"(a1), "S"(a2), "d"(a3) : "memory");
    return ret;
}

static inline _Noreturn void exit(int code)
{
    syscall3(SYS_EXIT, code, 0, 0);
    __builtin_unreachable();
}

static inline long write(const char *text, size_t len) { return syscall3(SYS_WRITE, (long)text, (long)len, 0); }
static inline void sleep(long ms) { syscall3(SYS_SLEEP, ms, 0, 0); }
static inline long uptime(void) { return syscall3(SYS_UPTIME, 0, 0, 0); }
static inline long getpid(void) { return syscall3(SYS_GETPID, 0, 0, 0); }

void print(const char *text);
void print_number(long n);

int main(void);

#endif
