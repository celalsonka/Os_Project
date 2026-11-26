/*
 * io.h — x86 port G/Ç (in/out komutları). Yalnızca arch/x86_64/ içinden kullanılır.
 *
 * x86'da bazı eski cihazlar (seri port, PS/2 klavye...) bellek adresiyle değil,
 * ayrı bir 16-bit "port" adres alanından erişilir; bunun için özel in/out komutları var.
 */
#ifndef ARCH_X86_64_IO_H
#define ARCH_X86_64_IO_H

#include <stdint.h>

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/* Meşgul bekleme döngülerinde işlemciye "bekliyorum" ipucu verir. */
static inline void cpu_relax(void)
{
    __asm__ volatile("pause");
}

#endif
