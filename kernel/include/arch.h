/*
 * arch.h — Mimariye özel kodun ortak kernel koduna sunduğu arayüz.
 *
 * Ortak kernel (kernel/) donanıma YALNIZCA bu fonksiyonlar üzerinden dokunur;
 * port I/O, MMIO, özel register, inline asm gibi detaylar arch/<mimari>/
 * altındaki uygulamada kalır. Yeni bir mimari eklemek = bu dosyadaki
 * fonksiyonları o mimari için yazmak.
 *   x86_64: arch/x86_64/  ·  aarch64 (ileride): arch/aarch64/
 */
#ifndef KERNEL_ARCH_H
#define KERNEL_ARCH_H

/* En erken donanım hazırlığı (kprintf'ten önce çağrılır): debug seri portu vb. */
void arch_early_init(void);

/* Temel debug kanalına tek bayt yaz (x86_64: COM1 · aarch64: PL011 UART).
 * Satır sonu dönüşümü (\n → \r\n) burada değil, konsol katmanında yapılır. */
void arch_serial_putc(char c);

/* Kesmeleri kapatıp işlemciyi kalıcı olarak durdurur. Geri dönmez. */
_Noreturn void arch_halt(void);

#endif /* KERNEL_ARCH_H */
