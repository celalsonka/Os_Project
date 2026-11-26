/*
 * arch.h — Mimariye özel kodun ortak kernel'e sunduğu arayüz.
 *
 * Ortak kod (kernel/) donanıma yalnızca bu fonksiyonlarla dokunur; her mimari
 * (şimdilik arch/x86_64/) bunları kendi yöntemiyle uygular. Dosyanın sonundaki
 * "kernel_*" fonksiyonları ters yöndedir: ortak kernel tanımlar, mimari çağırır.
 */
#ifndef ARCH_H
#define ARCH_H

#include <stdbool.h>
#include <stdint.h>

#include "boot_info.h"

#define PAGE_SIZE 4096
#define TIMER_HZ  100                           /* Zamanlayıcı kesmesi: saniyede 100 tik */

/* Kullanıcı programlarının sanal adres aralığı (her programın kendi adres alanında). */
#define USER_SPACE_BASE 0x0000008000000000ULL   /* 512 GiB */
#define USER_SPACE_END  0x0000010000000000ULL   /* 1 TiB */

/* ---- Başlatma ve işlemci ---- */
void arch_serial_init(void);
void arch_serial_putc(char c);
void arch_init(void);                   /* GDT, TSS, IDT, PIC, zamanlayıcı; kesmeler kapalı kalır */
_Noreturn void arch_halt(void);

/* ---- Kesme bayrağı: tek çekirdekte "kilit" kesmeleri kapatmaktır ---- */
void arch_enable_interrupts(void);
uint64_t arch_irq_save(void);           /* Kesmeleri kapatır, önceki durumu döndürür */
void arch_irq_restore(uint64_t state);
void arch_wait_for_interrupt(void);     /* Kesmeleri açar ve bir kesme gelene kadar uyur */

/* ---- Sayfalama. "space" bir adres alanıdır; 0 = çekirdeğin adres alanı ---- */
enum map_flags {
    MAP_WRITE       = 1 << 0,
    MAP_EXEC        = 1 << 1,
    MAP_USER        = 1 << 2,           /* Kullanıcı programı erişebilir */
    MAP_FRAMEBUFFER = 1 << 3,           /* Yazma birleştirmeli önbellek (ekran belleği) */
};
void arch_paging_init(const struct boot_info *bi);
bool arch_map(uint64_t space, uint64_t virt, uint64_t phys, int flags);
bool arch_translate(uint64_t space, uint64_t virt, uint64_t *phys, int *flags);
uint64_t arch_space_create(void);       /* Çekirdek yarısı paylaşılan yeni adres alanı; 0 = bellek yok */
void arch_space_destroy(uint64_t space);/* Kullanıcı yarısındaki tüm sayfaları da serbest bırakır */
void arch_space_switch(uint64_t space);

/* ---- Görevler ---- */
/* Yeni görevin yığınını, ilk arch_context_switch "entry"ye dönecek şekilde hazırlar. */
uint64_t arch_stack_init(uint64_t stack_top, void (*entry)(void));
void arch_context_switch(uint64_t *save_sp, uint64_t new_sp);
void arch_set_kernel_stack(uint64_t top);       /* Kullanıcı modundan kesme gelince kullanılacak yığın */
/* Halka 3'e geçer; programın ilk argümanı (RDI) arg olur. */
_Noreturn void arch_enter_user(uint64_t entry, uint64_t user_stack, uint64_t arg);

/* ---- Disk: tek sektör (512 bayt). disk 0 = açılış diski, 1 = kullanıcı diski ---- */
#define SECTOR_SIZE 512
bool arch_disk_read(int disk, uint64_t lba, void *buf);
bool arch_disk_write(int disk, uint64_t lba, const void *buf);

/* ---- Ortak kernel'in tanımladığı, mimarinin çağırdığı fonksiyonlar ---- */
void kernel_timer_tick(void);                   /* Her zamanlayıcı kesmesinde */
void kernel_key_pressed(uint32_t c);            /* Klavye kesmesinde: Unicode, '\n' '\b', Ctrl+C = 3 */
uint64_t kernel_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3);
_Noreturn void kernel_user_fault(void);         /* Kullanıcı programı işlemci hatası yaptı */

#endif
