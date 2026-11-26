/*
 * arch.h — Mimariye özel kodun ortak kernel'e sunduğu arayüz.
 *
 * Ortak kod (kernel/) donanıma yalnızca bu fonksiyonlarla dokunur. Her mimari
 * (şimdilik arch/x86_64/) bunları kendi yöntemiyle uygular.
 */
#ifndef ARCH_H
#define ARCH_H

#include <stdbool.h>
#include <stdint.h>

/* Seri port: temel debug çıkışı */
void arch_serial_init(void);
void arch_serial_putc(char c);

/* Bir tuşa basılana kadar bekler; karakterin Unicode kod noktasını döndürür.
 * Enter = '\n', Backspace = '\b', Tab = '\t'. */
uint32_t arch_keyboard_read(void);

/* İşlemciyi kalıcı olarak durdurur. */
_Noreturn void arch_halt(void);

#endif
