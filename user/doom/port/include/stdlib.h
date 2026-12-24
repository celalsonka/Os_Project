/* stdlib.h — Memory, numbers and program exit (port/libc.c). */
#ifndef STDLIB_H
#define STDLIB_H

#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *p, size_t size);
void free(void *p);
_Noreturn void exit(int code);
int abs(int n);
int atoi(const char *s);
int system(const char *command);        /* There is no shell to run: always -1 */

#endif
