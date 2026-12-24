/*
 * tty.h — Keyboard input: line reading, the foreground task, Ctrl+C.
 */
#ifndef TTY_H
#define TTY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reads a line up to Enter (echoes it, Backspace deletes); terminates it with '\0' and
 * returns its length. Only the foreground task reads; others wait until they are in front. */
size_t tty_read_line(char *line, size_t size);

/* The task that may read the keyboard (0 = the shell). Ctrl+C stops it. */
void tty_set_foreground(int task_id);
int tty_foreground(void);

/* The next key event of the foreground task: KEY_EVENT_PRESSED | key number (keymap.h), or 0
 * if there is none. The first call switches the task from lines to events. */
uint32_t tty_key_event(void);

/* The next key of the foreground task, not echoed: a character or KEY_NAV_* (syscall.h). If
 * there is none: waits, or returns 0 if wait is false. From the first call on the task also
 * gets Ctrl+C as a key instead of being stopped by it. */
uint32_t tty_read_key(bool wait);

#endif
