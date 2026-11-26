/*
 * panic.h — Kurtarılamaz hata: mesajı yaz ve sistemi durdur.
 */
#ifndef PANIC_H
#define PANIC_H

_Noreturn void panic(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Varsayım yanlışsa nerede olduğunu söyleyerek dur. */
#define kassert(cond)                                                         \
    do {                                                                      \
        if (!(cond))                                                          \
            panic("kassert basarisiz: %s (%s:%d)", #cond, __FILE__, __LINE__); \
    } while (0)

#endif
