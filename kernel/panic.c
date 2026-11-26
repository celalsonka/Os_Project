/*
 * panic.c — On an unrecoverable error, prints the message in red and halts the CPU.
 */
#include "panic.h"

#include <stdarg.h>

#include "arch.h"
#include "fbcon.h"
#include "kprintf.h"

void panic(const char *fmt, ...)
{
    arch_irq_save();                    /* From now on no task or interrupt may interfere */
    fbcon_set_color(COLOR_WHITE, COLOR_RED);
    kprintf("\nPANIC: ");
    va_list ap;
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);
    kprintf("\nSystem halted.\n");
    arch_halt();
}
