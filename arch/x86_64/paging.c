/*
 * paging.c — x86_64 sayfa tabloları: çekirdeğin adres alanı ve kullanıcı adres alanları.
 *
 * Sanal adres 4 seviyede çözülür: PML4 -> PDPT -> PD -> PT -> 4 KiB sayfa. Her tablo
 * 512 girdilik bir 4 KiB sayfadır; adresin 9'ar bitlik dört parçası sırayla indeks olur.
 * Son seviyedeki girdinin bitleri izinleri belirler: yazılabilir mi (W), kullanıcı erişebilir
 * mi (U), çalıştırılabilir mi (NX = çalıştırılamaz).
 *
 * Çekirdek adres alanı: tüm RAM birebir eşlenir (sanal = fiziksel; PMM'in verdiği sayfaya
 * doğrudan erişilebilsin diye), ama izinlerle: çekirdek kodu salt okunur+çalıştırılabilir,
 * salt okunur veri çalıştırılamaz, geri kalan her şey yazılabilir+çalıştırılamaz. Adres 0
 * eşlenmez: NULL işaretçi hatası anında sayfa hatası olur.
 * Kullanıcı adres alanı: çekirdeğin PML4'ünün kopyası (çekirdek yarısı ortak, U=0 olduğu
 * için programa kapalı) + PML4'ün 1. yuvasında (512 GiB) programa ait sayfalar.
 * Kaynak: Intel SDM Cilt 3A, Bölüm 4.5 ve 11.12 (PAT); OSDev "Paging".
 */
#include "arch.h"
#include "panic.h"
#include "pmm.h"
#include "string.h"
#include "x86_64.h"

#define PTE_PRESENT (1ULL << 0)
#define PTE_WRITE   (1ULL << 1)
#define PTE_USER    (1ULL << 2)
#define PTE_PWT     (1ULL << 3)     /* 4 KiB sayfada PAT indeksinin 0. biti -> PAT[1] */
#define PTE_NX      (1ULL << 63)
#define PTE_ADDR    0x000FFFFFFFFFF000ULL

#define MSR_EFER    0xC0000080
#define EFER_NXE    (1 << 11)       /* NX bitini etkinleştir */
#define MSR_PAT     0x277
#define PAT_WC      0x01            /* Yazma birleştirme (write-combining) */
#define CPUID_EXT_FEATURES 0x80000001
#define CPUID_NX    (1u << 20)
#define CR0_WP      (1 << 16)       /* Çekirdek de salt okunur sayfaya yazamasın */

#define USER_SLOT   1               /* USER_SPACE_BASE'in PML4 indeksi */
#define ENTRIES     512

extern char __text_start[], __text_end[], __rodata_end[];   /* linker.ld */

static uint64_t kernel_root;        /* Çekirdek PML4'ünün fiziksel adresi */
static uint64_t nx_bit;             /* İşlemci desteklemiyorsa 0 */

static uint64_t *table_at(uint64_t entry)
{
    return (uint64_t *)(entry & PTE_ADDR);     /* RAM birebir eşli: fiziksel = sanal */
}

static uint64_t root_of(uint64_t space)
{
    return space ? space : kernel_root;
}

/* virt'in son seviye girdisini bulur; create ise eksik ara tabloları oluşturur.
 * Ara girdiler en geniş izni (W, U) taşır; asıl izni son seviye belirler. */
static uint64_t *walk(uint64_t root, uint64_t virt, bool create)
{
    uint64_t *table = (uint64_t *)root;
    for (int shift = 39; shift > 12; shift -= 9) {
        uint64_t *entry = &table[(virt >> shift) & (ENTRIES - 1)];
        if (!(*entry & PTE_PRESENT)) {
            uint64_t page = create ? pmm_alloc() : 0;
            if (!page)
                return NULL;
            *entry = page | PTE_PRESENT | PTE_WRITE | PTE_USER;
        }
        table = table_at(*entry);
    }
    return &table[(virt >> 12) & (ENTRIES - 1)];
}

bool arch_map(uint64_t space, uint64_t virt, uint64_t phys, int flags)
{
    uint64_t root = root_of(space);
    uint64_t *pte = walk(root, virt, true);
    if (!pte)
        return false;
    *pte = phys | PTE_PRESENT | (flags & MAP_WRITE ? PTE_WRITE : 0) |
           (flags & MAP_USER ? PTE_USER : 0) | (flags & MAP_EXEC ? 0 : nx_bit) |
           (flags & MAP_FRAMEBUFFER ? PTE_PWT : 0);
    if (root == read_cr3())             /* İşlemcinin önbelleğindeki (TLB) eski çeviriyi at */
        __asm__ volatile("invlpg (%0)" : : "r"(virt) : "memory");
    return true;
}

bool arch_translate(uint64_t space, uint64_t virt, uint64_t *phys, int *flags)
{
    uint64_t *pte = walk(root_of(space), virt, false);
    if (!pte || !(*pte & PTE_PRESENT))
        return false;
    *phys = (*pte & PTE_ADDR) | (virt & (PAGE_SIZE - 1));
    *flags = (*pte & PTE_WRITE ? MAP_WRITE : 0) | (*pte & PTE_USER ? MAP_USER : 0) |
             (*pte & nx_bit ? 0 : MAP_EXEC);
    return true;
}

uint64_t arch_space_create(void)
{
    uint64_t root = pmm_alloc();
    if (root)       /* Çekirdek yarısı aynı alt tabloları gösterir: çekirdek her yerde aynı */
        memcpy((void *)root, (void *)kernel_root, PAGE_SIZE);
    return root;
}

/* level 3 = PDPT ... 1 = PT, 0 = sayfanın kendisi */
static void free_tree(uint64_t phys, int level)
{
    if (level > 0) {
        uint64_t *table = (uint64_t *)phys;
        for (int i = 0; i < ENTRIES; i++)
            if (table[i] & PTE_PRESENT)
                free_tree(table[i] & PTE_ADDR, level - 1);
    }
    pmm_free(phys);
}

void arch_space_destroy(uint64_t space)
{
    kassert(space && space != kernel_root && space != read_cr3());
    uint64_t *root = (uint64_t *)space;
    if (root[USER_SLOT] & PTE_PRESENT)
        free_tree(root[USER_SLOT] & PTE_ADDR, 3);
    pmm_free(space);
}

void arch_space_switch(uint64_t space)
{
    uint64_t root = root_of(space);
    if (root != read_cr3())
        __asm__ volatile("mov %0, %%cr3" : : "r"(root) : "memory");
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
    if (cpuid_edx(CPUID_EXT_FEATURES) & CPUID_NX) {
        wrmsr(MSR_EFER, rdmsr(MSR_EFER) | EFER_NXE);
        nx_bit = PTE_NX;
    }
    /* PAT (Page Attribute Table): sayfa önbellek türleri tablosu. 1. girdiyi yazma
     * birleştirmeli yapıyoruz; ekran belleğine yazmalar önbelleklenmeden ama toplu gider. */
    wrmsr(MSR_PAT, (rdmsr(MSR_PAT) & ~(0xFFULL << 8)) | ((uint64_t)PAT_WC << 8));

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
                panic("sayfa tablosu icin bellek yok");
    }
    for (uint64_t off = 0; off < bi->fb.size; off += PAGE_SIZE)
        arch_map(0, bi->fb.base + off, bi->fb.base + off, MAP_WRITE | MAP_FRAMEBUFFER);

    __asm__ volatile("mov %0, %%cr3" : : "r"(kernel_root) : "memory");
    uint64_t cr0;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0 | CR0_WP));
}
