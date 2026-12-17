/*
 * paging.c — aarch64 translation tables: the kernel's address space and user address spaces.
 *
 * The same design as x86's paging.c, because the two MMUs are strikingly similar: with 4 KiB
 * pages and 48-bit virtual addresses a translation also walks 4 levels (L0 -> L1 -> L2 -> L3
 * -> page), each table one 4 KiB page of 512 entries, indexed by 9 bits of the address.
 * So the layout is the same too: RAM identity mapped in L0 slot 0, the heap at 256 GiB,
 * every program's own pages in L0 slot 1 (512 GiB). TTBR0_EL1 holds the root (x86's CR3);
 * the second root register, TTBR1_EL1 (for a "higher half" kernel), is switched off.
 * Differences from x86:
 *   - permissions: AP bits (read-only, EL0 access), and two "execute never" bits, one for the
 *     kernel (PXN) and one for user programs (UXN), instead of a single NX;
 *   - memory type: an index into MAIR_EL1, a table of 8 types (normal cached RAM, device
 *     registers, non-cached video memory) instead of x86's PAT;
 *   - an Access Flag (AF) that must be set, or the first access faults;
 *   - no tagging of TLB entries (ASIDs) is used, so switching spaces flushes the TLB.
 * Sources: ARM ARM D8.2-D8.5 (translation, descriptors), D17.2 (MAIR_EL1, TCR_EL1).
 */
#include "arch.h"
#include "aarch64.h"
#include "panic.h"
#include "pmm.h"
#include "string.h"

#define PTE_VALID       (1ULL << 0)
#define PTE_TABLE       (1ULL << 1)     /* L0-L2: points to a table. L3: must be 1 for a page */
#define PTE_PAGE        (1ULL << 1)
#define PTE_ATTR(index) ((uint64_t)(index) << 2)        /* Memory type: MAIR slot */
#define PTE_EL0         (1ULL << 6)     /* AP[1]: accessible from EL0 (user programs) */
#define PTE_READ_ONLY   (1ULL << 7)     /* AP[2] */
#define PTE_INNER_SHARE (3ULL << 8)     /* Shareability: coherent with the other cores */
#define PTE_AF          (1ULL << 10)    /* Access flag */
#define PTE_PXN         (1ULL << 53)    /* Not executable in EL1 (kernel) */
#define PTE_UXN         (1ULL << 54)    /* Not executable in EL0 (user) */
#define PTE_ADDR        0x0000FFFFFFFFF000ULL

/* MAIR_EL1: 8 memory types, one byte each; a page names its type by slot number. */
#define ATTR_NORMAL     0               /* 0xFF: RAM, write-back cached */
#define ATTR_DEVICE     1               /* 0x00: device registers, every access goes out in order */
#define ATTR_NONCACHED  2               /* 0x44: RAM the GPU or a PCIe device reads, not cached */
#define MAIR_VALUE      (0xFFULL << (8 * ATTR_NORMAL) | 0x00ULL << (8 * ATTR_DEVICE) | \
                         0x44ULL << (8 * ATTR_NONCACHED))

/* TCR_EL1: T0SZ = 64 - 48 (48-bit addresses through TTBR0), table walks cached (IRGN0/ORGN0
 * = write-back) and inner shareable (SH0), 4 KiB granule (TG0 = 0), no TTBR1 walks (EPD1),
 * IPS = the physical address size the CPU supports (ID_AA64MMFR0_EL1.PARange). */
#define TCR_T0SZ_48     16
#define TCR_IRGN0_WB    (1ULL << 8)
#define TCR_ORGN0_WB    (1ULL << 10)
#define TCR_SH0_INNER   (3ULL << 12)
#define TCR_EPD1        (1ULL << 23)
#define TCR_IPS_SHIFT   32
#define PARANGE_MASK    0x7

#define SCTLR_M         (1 << 0)        /* MMU on */
#define SCTLR_C         (1 << 2)        /* Data cache on */

#define USER_SLOT       1               /* L0 index of USER_SPACE_BASE */
#define ENTRIES         512

extern char __text_start[], __text_end[], __rodata_end[];   /* linker.ld */

static uint64_t kernel_root;            /* Physical address of the kernel's L0 table */

static uint64_t root_of(uint64_t space)
{
    return space ? space : kernel_root;
}

static uint64_t *table_at(uint64_t entry)
{
    return (uint64_t *)(entry & PTE_ADDR);     /* RAM is identity mapped: physical = virtual */
}

/* Finds the L3 entry of virt; with create, missing tables are made on the way. */
static uint64_t *walk(uint64_t root, uint64_t virt, bool create)
{
    uint64_t *table = (uint64_t *)root;
    for (int shift = 39; shift > 12; shift -= 9) {
        uint64_t *entry = &table[(virt >> shift) & (ENTRIES - 1)];
        if (!(*entry & PTE_VALID)) {
            uint64_t page = create ? pmm_alloc() : 0;
            if (!page)
                return NULL;
            *entry = page | PTE_VALID | PTE_TABLE;
        }
        table = table_at(*entry);
    }
    return &table[(virt >> 12) & (ENTRIES - 1)];
}

/* Writes an L3 entry. The barrier (dsb) makes the write visible to the table walker; if the
 * space is active, the TLB may still hold the old translation of this address: drop it. */
static bool set_entry(uint64_t space, uint64_t virt, uint64_t entry)
{
    uint64_t root = root_of(space);
    uint64_t *pte = walk(root, virt, true);
    if (!pte)
        return false;
    *pte = entry;
    __asm__ volatile("dsb ishst" : : : "memory");
    if (root == read_sysreg(ttbr0_el1))
        __asm__ volatile("tlbi vaae1is, %0\n\tdsb ish\n\tisb" : : "r"(virt >> 12) : "memory");
    return true;
}

bool arch_map(uint64_t space, uint64_t virt, uint64_t phys, int flags)
{
    bool exec = flags & MAP_EXEC, user = flags & MAP_USER;
    uint64_t entry = phys | PTE_VALID | PTE_PAGE | PTE_AF | PTE_INNER_SHARE |
                     PTE_ATTR(flags & MAP_DEVICE ? ATTR_DEVICE :
                              flags & (MAP_FRAMEBUFFER | MAP_DMA) ? ATTR_NONCACHED : ATTR_NORMAL) |
                     (flags & MAP_WRITE ? 0 : PTE_READ_ONLY) | (user ? PTE_EL0 : 0) |
                     (exec && !user ? 0 : PTE_PXN) | (exec && user ? 0 : PTE_UXN);
    if (!set_entry(space, virt, entry))
        return false;
    /* A DMA page was RAM until now, so the cache may still hold its lines (the zeroes pmm_alloc
     * wrote): write them to RAM and drop them ("dc civac" works on the physical address,
     * whatever the mapping), or an evicted line could later overwrite what the device wrote. */
    if (flags & MAP_DMA) {
        uint64_t line = dcache_line();
        for (uint64_t a = virt; a < virt + PAGE_SIZE; a += line)
            __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
        __asm__ volatile("dsb sy" : : : "memory");
    }
    return true;
}

bool arch_translate(uint64_t space, uint64_t virt, uint64_t *phys, int *flags)
{
    uint64_t *pte = walk(root_of(space), virt, false);
    if (!pte || !(*pte & PTE_VALID))
        return false;
    bool user = *pte & PTE_EL0;
    *phys = (*pte & PTE_ADDR) | (virt & (PAGE_SIZE - 1));
    *flags = (*pte & PTE_READ_ONLY ? 0 : MAP_WRITE) | (user ? MAP_USER : 0) |
             (*pte & (user ? PTE_UXN : PTE_PXN) ? 0 : MAP_EXEC);
    return true;
}

uint64_t arch_space_create(void)
{
    uint64_t root = pmm_alloc();
    if (root)       /* The kernel half points to the same tables: the kernel is the same everywhere */
        memcpy((void *)root, (void *)kernel_root, PAGE_SIZE);
    return root;
}

/* level 3 = L1 table ... 1 = L3 table, 0 = the page itself */
static void free_tree(uint64_t phys, int level)
{
    if (level > 0) {
        uint64_t *table = (uint64_t *)phys;
        for (int i = 0; i < ENTRIES; i++)
            if (table[i] & PTE_VALID)
                free_tree(table[i] & PTE_ADDR, level - 1);
    }
    pmm_free(phys);
}

void arch_space_destroy(uint64_t space)
{
    kassert(space && space != kernel_root && space != read_sysreg(ttbr0_el1));
    uint64_t *root = (uint64_t *)space;
    if (root[USER_SLOT] & PTE_VALID)
        free_tree(root[USER_SLOT] & PTE_ADDR, 3);
    pmm_free(space);
}

/* Loads the new root and flushes the whole TLB (no ASIDs: all its entries are stale). */
static void load_root(uint64_t root)
{
    write_sysreg(ttbr0_el1, root);
    __asm__ volatile("isb\n\ttlbi vmalle1is\n\tdsb ish\n\tisb" : : : "memory");
}

void arch_space_switch(uint64_t space)
{
    uint64_t root = root_of(space);
    if (root != read_sysreg(ttbr0_el1))
        load_root(root);
}

/* Instructions are fetched through a separate instruction cache that does not see what the
 * data cache holds: after copying a program into memory, clean those lines to the point
 * where both meet (dc cvau) and invalidate the instruction cache (ic ialluis). */
void arch_code_written(uint64_t addr, uint64_t size)
{
    uint64_t line = dcache_line();
    for (uint64_t a = addr & ~(line - 1); a < addr + size; a += line)
        __asm__ volatile("dc cvau, %0" : : "r"(a) : "memory");
    __asm__ volatile("dsb ish\n\tic ialluis\n\tdsb ish\n\tisb" : : : "memory");
}

static int kernel_page_flags(uint64_t addr)
{
    if (addr >= (uint64_t)__text_start && addr < (uint64_t)__text_end)
        return MAP_EXEC;
    if (addr >= (uint64_t)__text_end && addr < (uint64_t)__rodata_end)
        return 0;
    return MAP_WRITE;
}

void arch_paging_init(const struct boot_info *bi)
{
    kernel_root = pmm_alloc();
    kassert(kernel_root);
    for (uint64_t i = 0; i < bi->mem_region_count; i++) {
        const struct mem_region *r = &bi->mem_map[i];
        if (r->type != MEM_USABLE)
            continue;
        uint64_t start = r->base & ~(uint64_t)(PAGE_SIZE - 1);
        kassert(r->base + r->length <= USER_SPACE_BASE);
        for (uint64_t p = start; p < r->base + r->length; p += PAGE_SIZE)
            if (p != 0 && !arch_map(0, p, p, kernel_page_flags(p)))
                panic("no memory for page tables");
    }
    for (uint64_t off = 0; off < bi->fb.size; off += PAGE_SIZE)
        arch_map(0, bi->fb.base + off, bi->fb.base + off, MAP_WRITE | MAP_FRAMEBUFFER);
    /* The peripherals' registers: device memory, never executable */
    for (uint64_t p = PERIPHERAL_BASE; p < PERIPHERAL_END; p += PAGE_SIZE)
        if (!set_entry(0, p, p | PTE_VALID | PTE_PAGE | PTE_AF | PTE_ATTR(ATTR_DEVICE) |
                             PTE_PXN | PTE_UXN))
            panic("no memory for page tables");

    write_sysreg(mair_el1, MAIR_VALUE);
    write_sysreg(tcr_el1, TCR_T0SZ_48 | TCR_IRGN0_WB | TCR_ORGN0_WB | TCR_SH0_INNER | TCR_EPD1 |
                          (read_sysreg(id_aa64mmfr0_el1) & PARANGE_MASK) << TCR_IPS_SHIFT);
    load_root(kernel_root);
    write_sysreg(sctlr_el1, read_sysreg(sctlr_el1) | SCTLR_M | SCTLR_C);
    __asm__ volatile("isb");
}
