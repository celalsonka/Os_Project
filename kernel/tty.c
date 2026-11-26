/*
 * tty.c — The kernel side of keyboard input.
 *
 * The keyboard interrupt hands every key to kernel_key_pressed; the key goes into a ring
 * buffer and the waiting reader is woken (task_wake). Only one task reads the keyboard: the
 * "foreground" task. When the shell runs a program in the foreground it hands the keyboard
 * over; Ctrl+C stops that program. Line editing (echo, Backspace) happens here, so the shell
 * and the read system call of programs share the same code.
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
static uint32_t head, tail;             /* Changed with interrupts disabled */
static int foreground;                  /* Id of the foreground task */
static const char input_event;          /* Wait channel: "a key arrived or the foreground changed" */

void kernel_key_pressed(uint32_t c)
{
    if (c == KEY_CTRL_C) {
        int target = foreground;
        if (target != 0) {
            kprintf("^C\n");            /* Print first: if the target is running we never return */
            task_kill(target);
        }
        return;
    }
    if (head - tail < BUFFER_SIZE)      /* A full buffer drops the key */
        buffer[head++ % BUFFER_SIZE] = c;
    task_wake(&input_event);
}

void tty_set_foreground(int task_id)
{
    uint64_t irq = arch_irq_save();
    foreground = task_id;
    task_wake(&input_event);            /* The new foreground task may be waiting to read */
    arch_irq_restore(irq);
}

int tty_foreground(void)
{
    return foreground;
}

/* Waits for a key. Call with interrupts disabled (see task_block). */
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
            do                          /* Also remove UTF-8 continuation bytes (10xxxxxx) */
                len--;
            while (len > 0 && ((uint8_t)line[len] & 0xC0) == 0x80);
            kprintf("\b \b");           /* Step back, overwrite with a space, step back again */
            continue;
        }
        if (c < 0x20)                   /* Tab, Esc and other control characters are ignored */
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
