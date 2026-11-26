/*
 * heap.h — Çekirdek heap'i: değişken boyutlu bellek (kmalloc/kfree).
 */
#ifndef HEAP_H
#define HEAP_H

#include <stddef.h>

void heap_init(void);

/* 16 bayt hizalı bellek; yer yoksa NULL. */
void *kmalloc(size_t size);
void kfree(void *ptr);

size_t heap_free_bytes(void);

#endif
