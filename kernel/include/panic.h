/*
 * panic.h — Unrecoverable errors: print the message and stop the system.
 */
#ifndef PANIC_H
#define PANIC_H

_Noreturn void panic(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* If an assumption does not hold, stop and say where. */
#define kassert(cond)                                                         \
    do {                                                                      \
        if (!(cond))                                                          \
            panic("assertion failed: %s (%s:%d)", #cond, __FILE__, __LINE__); \
    } while (0)

#endif
