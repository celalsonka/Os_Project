/*
 * panic.c — Kurtarılamaz hatada mesajı kırmızıyla yazıp işlemciyi durdurur.
 */
#include "panic.h"

#include <stdarg.h>

#include "arch.h"
#include "fbcon.h"
#include "kprintf.h"

void panic(const char *fmt, ...)
{
    arch_irq_save();                    /* Artık hiçbir görev ya da kesme araya girmesin */
    fbcon_set_color(COLOR_WHITE, COLOR_RED);
    kprintf("\nPANIC: ");
    va_list ap;
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);
    kprintf("\nSistem durduruldu.\n");
    arch_halt();
}
