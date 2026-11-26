/*
 * process.h — Starting user programs (ring 3) and waiting for them.
 */
#ifndef PROCESS_H
#define PROCESS_H

#include <stdbool.h>

/* Starts the executable "name" from the file system in a new address space. A "x.c" file
 * is compiled and run by the OS's C compiler ("cc -r x.c"). attach: the caller will wait
 * for the child's exit code (process_wait); otherwise the program is detached (background).
 * Returns the task number or -1. */
int process_spawn(const char *name, const char *arg, bool attach);

/* Waits for a child to end. If the caller is in the foreground, the keyboard is handed to
 * the child meanwhile. */
bool process_wait(int id, int *exit_code);

#endif
