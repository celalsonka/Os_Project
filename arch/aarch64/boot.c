/*
 * boot.c — Fills in boot_info and enters the portable kernel (aarch64).
 *
 * On the PC, Stage 2 asks the BIOS for the memory map and the screen and writes boot_info.
 * The Pi has no BIOS and our kernel is loaded directly by the firmware, so this file does
 * that job itself (asking the GPU firmware through the mailbox), then calls kernel_main
 * exactly like x86's entry.asm does.
 */
#include "arch.h"
#include "aarch64.h"

const char arch_name[] = "aarch64, Raspberry Pi 4";

_Noreturn void arch_boot(void);         /* Called from entry.S */

/* boot_info ends in a flexible array: the one memory region follows it directly. */
static struct {
    struct boot_info info;
    struct mem_region region;
} boot;
_Static_assert(__builtin_offsetof(__typeof__(boot), region) == __builtin_offsetof(struct boot_info, mem_map),
               "the region is mem_map[0]");

void arch_boot(void)
{
    boot.info.magic = BOOT_INFO_MAGIC;
    boot.info.version = BOOT_INFO_VERSION;
    mailbox_boot_info(&boot.info, &boot.region);
    kernel_main(&boot.info);
}
