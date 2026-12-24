/*
 * arch.h — The interface between the portable kernel and architecture-specific code.
 *
 * Portable code (kernel/) touches the hardware only through these functions; each
 * architecture (for now arch/x86_64/) implements them its own way. The "kernel_*"
 * functions at the end go the other way: the portable kernel defines them, the
 * architecture code calls them.
 */
#ifndef ARCH_H
#define ARCH_H

#include <stdbool.h>
#include <stdint.h>

#include "boot_info.h"

#define PAGE_SIZE 4096
#define TIMER_HZ  100                           /* Timer interrupts per second */

/* Virtual address range of user programs (inside each program's own address space). */
#define USER_SPACE_BASE 0x0000008000000000ULL   /* 512 GiB */
#define USER_SPACE_END  0x0000010000000000ULL   /* 1 TiB */

/* ---- Start-up and CPU ---- */
extern const char arch_name[];          /* e.g. "x86_64, BIOS", shown in the banner */
void arch_serial_init(void);
void arch_serial_putc(char c);
void arch_init(void);                   /* GDT, TSS, IDT, PIC, timer; interrupts stay off */
_Noreturn void arch_halt(void);

/* ---- Interrupt flag: on a single CPU, "taking a lock" means disabling interrupts ---- */
void arch_enable_interrupts(void);
uint64_t arch_irq_save(void);           /* Disables interrupts, returns the previous state */
void arch_irq_restore(uint64_t state);
void arch_wait_for_interrupt(void);     /* Enables interrupts and sleeps until one arrives */

/* ---- Paging. A "space" is an address space; 0 = the kernel's ---- */
enum map_flags {
    MAP_WRITE       = 1 << 0,
    MAP_EXEC        = 1 << 1,
    MAP_USER        = 1 << 2,           /* Accessible to user programs */
    MAP_FRAMEBUFFER = 1 << 3,           /* Write-combining (video memory) */
    MAP_DEVICE      = 1 << 4,           /* Device registers: not cached, accesses in order */
    /* RAM a device reads and writes by itself (DMA). Not cached where devices do not see the
     * CPU's caches (the Pi's PCIe); on the PC they do, so there it is ordinary RAM. */
    MAP_DMA         = 1 << 5,
};
void arch_paging_init(const struct boot_info *bi);
bool arch_map(uint64_t space, uint64_t virt, uint64_t phys, int flags);
bool arch_translate(uint64_t space, uint64_t virt, uint64_t *phys, int *flags);
uint64_t arch_space_create(void);       /* New space sharing the kernel half; 0 = out of memory */
void arch_space_destroy(uint64_t space);/* Also frees every page of the user half */
void arch_space_switch(uint64_t space);
/* Code was just copied to [addr, addr+size): make the CPU's instruction fetches see it. */
void arch_code_written(uint64_t addr, uint64_t size);

/* ---- Tasks ---- */
/* Prepares a new task's stack so that the first arch_context_switch "returns" to entry. */
uint64_t arch_stack_init(uint64_t stack_top, void (*entry)(void));
void arch_context_switch(uint64_t *save_sp, uint64_t new_sp);
void arch_set_kernel_stack(uint64_t top);       /* Stack used when an interrupt comes from user mode */
/* Drops to ring 3; arg becomes the program's first argument (RDI). */
_Noreturn void arch_enter_user(uint64_t entry, uint64_t user_stack, uint64_t arg);

/* ---- Disk: one 512-byte sector at a time. disk 0 = boot disk, 1 = user disk ---- */
#define SECTOR_SIZE 512
bool arch_disk_read(int disk, uint64_t lba, void *buf);
bool arch_disk_write(int disk, uint64_t lba, const void *buf);
bool arch_disk_flush(int disk);         /* Write barrier: earlier writes are now durable */

/* ---- USB: the xHCI controller sits on the PCI bus. Finding it and switching it on is the
 * architecture's job (the PC's firmware set PCI up already, the Pi's did not). ---- */
uint64_t arch_xhci_base(void);          /* Physical address of its registers; 0 = none */
/* Our writes to DMA memory reach RAM before the next device register write, and our reads of
 * DMA memory are not done before the reads that came first in the program. */
void arch_dma_barrier(void);

/* ---- Defined by the portable kernel, called by the architecture code ---- */
_Noreturn void kernel_main(struct boot_info *bi);    /* After the architecture's start-up code */
void kernel_timer_tick(void);                   /* On every timer interrupt */
void kernel_key_pressed(uint32_t c);            /* On a key press: Unicode, '\n' '\b', Ctrl+C = 3, KEY_NAV_* */
void kernel_key_event(uint8_t key, bool pressed); /* Every press and release (key number of keymap.h), for games */
uint64_t kernel_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4);
_Noreturn void kernel_user_fault(void);         /* A user program caused a CPU fault */

#endif
