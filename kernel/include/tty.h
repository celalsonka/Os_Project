/*
 * tty.h — Keyboard input: line reading, the foreground task, Ctrl+C.
 */
#ifndef TTY_H
#define TTY_H

#include <stddef.h>

/* Reads a line up to Enter (echoes it, Backspace deletes); terminates it with '\0' and
 * returns its length. Only the foreground task reads; others wait until they are in front. */
size_t tty_read_line(char *line, size_t size);

/* The task that may read the keyboard (0 = the shell). Ctrl+C stops it. */
void tty_set_foreground(int task_id);
int tty_foreground(void);

#endif
