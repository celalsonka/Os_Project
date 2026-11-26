/*
 * heap.h — The kernel heap: variable-sized memory (kmalloc/kfree).
 */
#ifndef HEAP_H
#define HEAP_H

#include <stddef.h>

void heap_init(void);

/* 16-byte aligned memory, or NULL if there is no room. */
void *kmalloc(size_t size);
void kfree(void *ptr);

size_t heap_free_bytes(void);

#endif
