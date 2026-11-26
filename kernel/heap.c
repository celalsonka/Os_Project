/*
 * heap.c — First-fit heap allocator.
 *
 * The heap is a fixed virtual window of the kernel address space (HEAP_BASE); at boot,
 * pages from the PMM are mapped into it. The physical pages may be scattered, but the
 * virtual addresses are contiguous: the basic gain of virtual memory.
 * The window is split into consecutive blocks, each starting with a 16-byte header:
 *   [header | data ...][header | data ...] ...
 * kmalloc: scan from the start, take the first free block that is large enough, turn the
 * rest into a new free block. kfree: free the block, then merge neighbouring free blocks
 * (against fragmentation). A magic number in the header catches bad pointers and double frees.
 */
#include "heap.h"

#include <stdint.h>

#include "arch.h"
#include "panic.h"
#include "pmm.h"

#define HEAP_BASE   0x0000004000000000ULL   /* 256 GiB: above the identity mapping of RAM */
#define HEAP_SIZE   (8 * 1024 * 1024)
#define ALIGNMENT   16
#define BLOCK_MAGIC 0x4B4F4C42              /* "BLOK" in ASCII */

struct block {
    uint64_t size;          /* Data bytes after the header */
    uint32_t magic;
    uint32_t used;
};
_Static_assert(sizeof(struct block) == ALIGNMENT, "the header keeps the data aligned");

static struct block *heap_start;
static struct block *heap_end;

static struct block *next_block(struct block *b)
{
    return (struct block *)((uint8_t *)(b + 1) + b->size);
}

void heap_init(void)
{
    for (uint64_t off = 0; off < HEAP_SIZE; off += PAGE_SIZE) {
        uint64_t page = pmm_alloc();
        if (!page || !arch_map(0, HEAP_BASE + off, page, MAP_WRITE))
            panic("no memory for the heap");
    }
    heap_start = (struct block *)HEAP_BASE;
    heap_end = (struct block *)(HEAP_BASE + HEAP_SIZE);
    *heap_start = (struct block){ HEAP_SIZE - sizeof(struct block), BLOCK_MAGIC, 0 };
}

void *kmalloc(size_t size)
{
    size = size ? (size + ALIGNMENT - 1) & ~(size_t)(ALIGNMENT - 1) : ALIGNMENT;
    uint64_t irq = arch_irq_save();
    for (struct block *b = heap_start; b < heap_end; b = next_block(b)) {
        if (b->used || b->size < size)
            continue;
        if (b->size >= size + sizeof(struct block) + ALIGNMENT) {  /* Split if the rest is big enough */
            struct block *rest = (struct block *)((uint8_t *)(b + 1) + size);
            *rest = (struct block){ b->size - size - sizeof(struct block), BLOCK_MAGIC, 0 };
            b->size = size;
        }
        b->used = 1;
        arch_irq_restore(irq);
        return b + 1;
    }
    arch_irq_restore(irq);
    return NULL;
}

void kfree(void *ptr)
{
    if (!ptr)
        return;
    struct block *b = (struct block *)ptr - 1;
    uint64_t irq = arch_irq_save();
    if (b->magic != BLOCK_MAGIC || !b->used)
        panic("kfree: invalid pointer or double free %p", ptr);
    b->used = 0;
    for (struct block *c = heap_start; c < heap_end; c = next_block(c)) {
        struct block *n;
        while (!c->used && (n = next_block(c)) < heap_end && !n->used) {
            c->size += sizeof(struct block) + n->size;
            n->magic = 0;               /* The old header is no longer valid */
        }
    }
    arch_irq_restore(irq);
}

size_t heap_free_bytes(void)
{
    size_t total = 0;
    uint64_t irq = arch_irq_save();
    for (struct block *b = heap_start; b < heap_end; b = next_block(b))
        if (!b->used)
            total += b->size;
    arch_irq_restore(irq);
    return total;
}
