/*
 * tty.c — Klavye girdisinin çekirdek tarafı.
 *
 * Klavye kesmesi her tuşu kernel_key_pressed'e verir; tuş bir halka tampona girer ve
 * bekleyen okuyucu uyandırılır (task_wake). Klavyeyi tek bir görev okur: "ön plan" görevi.
 * Komut satırı bir programı ön planda çalıştırırken klavyeyi ona devreder; Ctrl+C o
 * programı durdurur. Satır düzenleme (yansıtma, Backspace) burada yapılır: hem komut satırı
 * hem de programların read sistem çağrısı aynı kodu kullanır.
 */
#include "tty.h"

#include <stdint.h>

#include "arch.h"
#include "fbcon.h"
#include "kprintf.h"
#include "string.h"
#include "task.h"
#include "utf8.h"

#define BUFFER_SIZE 64
#define KEY_CTRL_C  0x03

static uint32_t buffer[BUFFER_SIZE];
static uint32_t head, tail;             /* Kesmeler kapalıyken değişir */
static int foreground;                  /* Ön plan görevinin numarası */
static const char input_event;          /* Bekleme kanalı: "tuş geldi ya da ön plan değişti" */

void kernel_key_pressed(uint32_t c)
{
    if (c == KEY_CTRL_C) {
        int target = foreground;
        if (target != 0) {
            kprintf("^C\n");            /* Önce yaz: durdurulan çalışan görevse dönülmez */
            task_kill(target);
        }
        return;
    }
    if (head - tail < BUFFER_SIZE)      /* Tampon doluysa tuş düşer */
        buffer[head++ % BUFFER_SIZE] = c;
    task_wake(&input_event);
}

void tty_set_foreground(int task_id)
{
    uint64_t irq = arch_irq_save();
    foreground = task_id;
    task_wake(&input_event);            /* Ön plana geçen görev beklemekteyse okumaya başlasın */
    arch_irq_restore(irq);
}

int tty_foreground(void)
{
    return foreground;
}

/* Bir tuş bekler. Kesmeler kapalıyken çağrılır (bkz. task_block). */
static uint32_t read_key(void)
{
    while (tail == head || task_current()->id != foreground)
        task_block(&input_event);
    return buffer[tail++ % BUFFER_SIZE];
}

size_t tty_read_line(char *line, size_t size)
{
    size_t len = 0;
    uint64_t irq = arch_irq_save();
    for (;;) {
        fbcon_cursor(true);
        uint32_t c = read_key();
        fbcon_cursor(false);

        if (c == '\n') {
            kprintf("\n");
            break;
        }
        if (c == '\b') {
            if (len == 0)
                continue;
            do                          /* UTF-8 devam baytlarını (10xxxxxx) da sil */
                len--;
            while (len > 0 && ((uint8_t)line[len] & 0xC0) == 0x80);
            kprintf("\b \b");           /* Geri git, boşlukla ez, yine geri git */
            continue;
        }
        if (c < 0x20)                   /* Tab, Esc ve diğer kontrol karakterleri yok */
            continue;
        char bytes[5];
        size_t n = (size_t)utf8_encode(c, bytes);
        if (len + n >= size)
            continue;
        bytes[n] = '\0';
        memcpy(line + len, bytes, n);
        len += n;
        kprintf("%s", bytes);
    }
    line[len] = '\0';
    arch_irq_restore(irq);
    return len;
}
