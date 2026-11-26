/*
 * serial.c — COM1 seri portu (16550 UART). Kernel'in temel debug çıkışı.
 *
 * QEMU seri portu bir dosyaya veya terminale bağlar; ekran çalışmasa bile
 * kernel'in yazdıkları buradan görülür. Kaynak: OSDev "Serial Ports".
 */
#include "arch.h"
#include "x86_64.h"

#define COM1            0x3F8
#define REG_DATA        0       /* Gönderilecek/alınan bayt (DLAB=0) */
#define REG_INT_ENABLE  1       /* Kesme izinleri (DLAB=0) */
#define REG_DIV_LOW     0       /* Baud bölücü düşük bayt (DLAB=1) */
#define REG_DIV_HIGH    1       /* Baud bölücü yüksek bayt (DLAB=1) */
#define REG_FIFO        2
#define REG_LINE_CTRL   3
#define REG_MODEM_CTRL  4
#define REG_LINE_STATUS 5

#define LINE_DLAB       0x80    /* Bölücü yazmaçlarına erişim anahtarı */
#define LINE_8N1        0x03    /* 8 veri biti, eşlik yok, 1 durma biti */
#define STATUS_TX_EMPTY 0x20    /* Gönderme tamponu boş */
#define BAUD_DIVISOR    1       /* 115200 / 1 = 115200 baud */

void arch_serial_init(void)
{
    outb(COM1 + REG_INT_ENABLE, 0x00);          /* Kesme yok: yoklama (polling) ile çalışıyoruz */
    outb(COM1 + REG_LINE_CTRL, LINE_DLAB);
    outb(COM1 + REG_DIV_LOW, BAUD_DIVISOR);
    outb(COM1 + REG_DIV_HIGH, 0);
    outb(COM1 + REG_LINE_CTRL, LINE_8N1);       /* DLAB'ı da kapatır */
    outb(COM1 + REG_FIFO, 0xC7);                /* FIFO aç ve temizle */
    outb(COM1 + REG_MODEM_CTRL, 0x03);          /* DTR + RTS: "hazırım" sinyalleri */
}

void arch_serial_putc(char c)
{
    while (!(inb(COM1 + REG_LINE_STATUS) & STATUS_TX_EMPTY))
        cpu_relax();
    outb(COM1 + REG_DATA, (uint8_t)c);
}
