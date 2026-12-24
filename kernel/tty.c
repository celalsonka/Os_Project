/*
 * tty.c — The kernel side of keyboard input.
 *
 * The keyboard interrupt hands every key to kernel_key_pressed; the key goes into a ring
 * buffer and the waiting reader is woken (task_wake). Only one task reads the keyboard: the
 * "foreground" task. When the shell runs a program in the foreground it hands the keyboard
 * over; Ctrl+C stops that program. Line editing (echo, Backspace) happens here, so the shell
 * and the read system call of programs share the same code.
 * A game reads key presses and releases instead of lines (key_event system call): once the
 * foreground task asks for an event, keys go into a second ring buffer as events.
 * A full-screen program (word) reads single keys without echo (read_key system call).
 */
#include "tty.h"

#include <stdint.h>

#include "arch.h"
#include "fbcon.h"
#include "kprintf.h"
#include "string.h"
#include "syscall.h"
#include "task.h"
#include "utf8.h"

#define BUFFER_SIZE 64
#define KEY_CTRL_C  0x03

static uint32_t buffer[BUFFER_SIZE];
static uint32_t head, tail;             /* Changed with interrupts disabled */
static int foreground;                  /* Id of the foreground task */
static const char input_event;          /* Wait channel: "a key arrived or the foreground changed" */
static uint16_t events[BUFFER_SIZE];    /* KEY_EVENT_PRESSED | key number */
static uint32_t event_head, event_tail;
static int event_reader;                /* The task reading events (0 = none): keys skip the line buffer */
static int key_reader;                  /* The task using read_key (0 = none): Ctrl+C is a key for it */

/* Does the foreground task read events? (A task that has ended is no longer in front.) */
static bool events_wanted(void)
{
    return event_reader != 0 && event_reader == foreground;
}

void kernel_key_event(uint8_t key, bool pressed)
{
    if (events_wanted() && event_head - event_tail < BUFFER_SIZE)
        events[event_head++ % BUFFER_SIZE] = (pressed ? KEY_EVENT_PRESSED : 0) | key;
}

uint32_t tty_key_event(void)
{
    uint64_t irq = arch_irq_save();
    uint32_t e = 0;
    int self = task_current()->id;
    if (self == foreground) {
        if (event_reader != self) {     /* First call: from now on this task gets events */
            event_reader = self;
            event_tail = event_head;
        }
        if (event_tail != event_head)
            e = events[event_tail++ % BUFFER_SIZE];
    }
    arch_irq_restore(irq);
    return e;
}

void kernel_key_pressed(uint32_t c)
{
    /* In a word processor Ctrl+C means "copy": stopping it would lose the document */
    if (c == KEY_CTRL_C && !(key_reader != 0 && key_reader == foreground)) {
        int target = foreground;
        if (target != 0) {
            kprintf("^C\n");            /* Print first: if the target is running we never return */
            task_kill(target);
        }
        return;
    }
    if (events_wanted())                /* The game gets the key as an event instead */
        return;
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

uint32_t tty_read_key(bool wait)
{
    uint64_t irq = arch_irq_save();
    int self = task_current()->id;
    key_reader = self;
    uint32_t c = 0;
    if (wait || (tail != head && self == foreground))
        c = read_key();
    arch_irq_restore(irq);
    return c;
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
        if (c < 0x20 || c >= KEY_NAV_UP)    /* Tab, Esc, other control characters, arrows: ignored */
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
