/*
 * arch.h — Mimariye özel kodun ortak kernel koduna sunduğu arayüz.
 *
 * Ortak kernel (kernel/) yalnızca bu fonksiyonları çağırır; port I/O,
 * MMIO, özel register gibi detaylar arch/<mimari>/ altındaki uygulamada kalır.
 * x86_64: arch/x86_64/  ·  aarch64 (ileride): arch/aarch64/
 */
#ifndef KERNEL_ARCH_H
#define KERNEL_ARCH_H

/* Temel debug kanalı: seri port (x86_64: COM1 · aarch64: PL011 UART) */
void arch_serial_init(void);
void arch_serial_putc(char c);

#endif /* KERNEL_ARCH_H */
