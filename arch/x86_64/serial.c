/*
 * serial.c — x86_64 seri port (COM1, 16550 UART) sürücüsü.
 *
 * x86'da COM1'in register'larına bellek adresiyle değil, ayrı bir
 * "I/O port" adres alanı üzerinden in/out komutlarıyla erişilir.
 * QEMU bu çıktıyı -serial ile terminale ya da build/.../serial.log'a yönlendirir.
 */
#include <stdint.h>
#include "arch.h"

#define COM1 0x3F8  /* COM1'in taban I/O portu; register'lar bunun üstüne offset */

/* outb: AL'deki baytı DX'teki porta yaz. "Nd": port 0-255 ise sabit, değilse DX. */
static inline void outb(uint16_t port, uint8_t val)
{
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

/* inb: porttan bir bayt oku. */
static inline uint8_t inb(uint16_t port)
{
    uint8_t val;
    __asm__ volatile ("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

void arch_serial_init(void)
{
    /* Firmware COM1'i zaten ayarlamış olabilir; yine de kendimiz ayarlıyoruz,
     * kernel firmware'in bıraktığı duruma güvenmemeli. */
    outb(COM1 + 1, 0x00);  /* IER: UART kesmelerini kapat (henüz IDT yok) */
    outb(COM1 + 3, 0x80);  /* LCR: DLAB=1 → port 0/1 artık hız böleni register'ı */
    outb(COM1 + 0, 0x01);  /* Bölen düşük bayt: 115200 / 1 = 115200 baud */
    outb(COM1 + 1, 0x00);  /* Bölen yüksek bayt */
    outb(COM1 + 3, 0x03);  /* LCR: 8 bit veri, parity yok, 1 stop bit (8N1); DLAB=0 */
    outb(COM1 + 2, 0xC7);  /* FCR: FIFO'yu aç, alma/gönderme FIFO'larını temizle */
    outb(COM1 + 4, 0x03);  /* MCR: DTR + RTS hatlarını etkinleştir */
}

void arch_serial_putc(char c)
{
    /* LSR bit 5 (THRE): gönderme register'ı boş, yeni bayt yazılabilir. */
    while ((inb(COM1 + 5) & 0x20) == 0)
        ;
    outb(COM1 + 0, (uint8_t)c);
}
