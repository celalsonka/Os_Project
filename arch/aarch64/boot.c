/*
 * boot.c — Fills in boot_info and enters the portable kernel (aarch64).
 *
 * On the PC, Stage 2 asks the BIOS for the memory map and the screen and writes boot_info.
 * The Pi has no BIOS and our kernel is loaded directly by the firmware, so this file does
 * that job itself, then calls kernel_main exactly like x86's entry.asm does.
 */
#include "arch.h"
#include "aarch64.h"

_Noreturn void arch_boot(void);         /* Called from entry.S */

static struct boot_info boot_info;

void arch_boot(void)
{
    boot_info.magic = BOOT_INFO_MAGIC;
    boot_info.version = BOOT_INFO_VERSION;
    kernel_main(&boot_info);
}
