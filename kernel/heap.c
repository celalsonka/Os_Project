/*
 * heap.c — İlk-uyan (first-fit) heap ayırıcı.
 *
 * Heap, çekirdek adres alanında sabit bir sanal penceredir (HEAP_BASE); açılışta PMM'den
 * alınan sayfalar bu pencereye eşlenir. Fiziksel sayfalar dağınık olsa da sanal adresler
 * ardışık olur: sanal belleğin temel kazancı.
 * Pencere ardışık bloklara bölünür; her bloğun başında 16 baytlık bir başlık var:
 *   [başlık | veri ...][başlık | veri ...] ...
 * kmalloc: baştan tara, yeterince büyük ilk boş bloğu al, artanı yeni bir boş blok yap.
 * kfree: bloğu boşalt, sonra yan yana boş blokları birleştir (parçalanmayı önler).
 * Başlıktaki sihirli sayı, bozuk işaretçi ya da çift kfree'yi yakalar.
 */
#include "heap.h"

#include <stdint.h>

#include "arch.h"
#include "panic.h"
#include "pmm.h"

#define HEAP_BASE   0x0000004000000000ULL   /* 256 GiB: RAM'in birebir eşlemesinin üstü */
#define HEAP_SIZE   (8 * 1024 * 1024)
#define ALIGNMENT   16
#define BLOCK_MAGIC 0x4B4F4C42              /* "BLOK" */

struct block {
    uint64_t size;          /* Başlıktan sonraki veri baytı */
    uint32_t magic;
    uint32_t used;
};
_Static_assert(sizeof(struct block) == ALIGNMENT, "baslik veriyi hizali tutmali");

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
            panic("heap icin bellek yok");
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
        if (b->size >= size + sizeof(struct block) + ALIGNMENT) {  /* Artan yeterliyse böl */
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
        panic("kfree: gecersiz ya da cift serbest birakma %p", ptr);
    b->used = 0;
    for (struct block *c = heap_start; c < heap_end; c = next_block(c)) {
        struct block *n;
        while (!c->used && (n = next_block(c)) < heap_end && !n->used) {
            c->size += sizeof(struct block) + n->size;
            n->magic = 0;               /* Eski başlık artık geçersiz */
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
