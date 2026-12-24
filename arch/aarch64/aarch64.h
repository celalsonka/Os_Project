/*
 * aarch64.h — Internal header of the aarch64 / Raspberry Pi 4 layer (used only in arch/aarch64/).
 *
 * Memory-mapped I/O: on ARM there are no in/out ports; every device register is an address.
 * The BCM2711 (the Pi 4's chip) puts its peripherals at 0xFE000000 ("low peripheral" mode, the
 * firmware's default) and the ARM-local ones, e.g. the GIC, at 0xFF800000.
 * Sources: BCM2711 ARM Peripherals datasheet, section 1.2; ARM Architecture Reference
 * Manual for A-profile (ARM ARM), chapter D1 (exceptions) and D8 (MMU).
 */
#ifndef ARCH_AARCH64_H
#define ARCH_AARCH64_H

#include <stdbool.h>
#include <stdint.h>

#include "boot_info.h"

#define PERIPHERAL_BASE 0xFE000000ULL           /* BCM2711 datasheet 1.2.4 (low peripheral mode) */
#define PERIPHERAL_END  0x100000000ULL          /* ... up to 4 GiB: peripherals + ARM-local (GIC) */
#define GPIO_BASE       (PERIPHERAL_BASE + 0x200000)

/* Registers saved on an exception, in the order vectors.S stores them (struct layout =
 * stack layout). x0-x30 + the user stack pointer + where to return (ELR) and the saved
 * processor state (SPSR). */
struct regs {
    uint64_t x[31];
    uint64_t sp_el0;
    uint64_t elr;
    uint64_t spsr;
};

static inline uint32_t mmio_read(uint64_t addr)
{
    return *(volatile uint32_t *)addr;
}

static inline void mmio_write(uint64_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}

/* Reads/writes a system register by name, e.g. read_sysreg(esr_el1). */
#define read_sysreg(name) ({                                    \
    uint64_t v_;                                                \
    __asm__ volatile("mrs %0, " #name : "=r"(v_));              \
    v_;                                                         \
})
#define write_sysreg(name, value) \
    __asm__ volatile("msr " #name ", %0" : : "r"((uint64_t)(value)) : "memory")

/* Size of the smallest data cache line in bytes, for cache maintenance loops:
 * CTR_EL0.DminLine (bits 19:16) is log2 of the number of 4-byte words. */
static inline uint64_t dcache_line(void)
{
    return 4ULL << ((read_sysreg(ctr_el0) >> 16) & 0xF);
}

/* Time limits use the generic timer's counter (CNTPCT_EL0, CNTFRQ_EL0 ticks per second):
 * deadline(ms) is the counter value ms milliseconds from now. */
static inline uint64_t deadline(uint32_t ms)
{
    return read_sysreg(cntpct_el0) + read_sysreg(cntfrq_el0) * ms / 1000;
}

static inline bool past(uint64_t when) { return read_sysreg(cntpct_el0) >= when; }

extern bool board_has_pcie;                 /* boot.c: from the firmware's device tree */
void exception_init(void);
void mailbox_boot_info(struct boot_info *bi, struct mem_region *region);
uint32_t mailbox_clock_rate(uint32_t clock_id);
bool mailbox_notify_xhci_reset(uint32_t pci_address);
void gic_init(void);
void timer_init(void);
void irq_handle(void);
void serial_enable_irq(void);
void serial_irq(void);

#endif
