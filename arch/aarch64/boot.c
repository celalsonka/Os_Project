/*
 * boot.c — Fills in boot_info and enters the portable kernel (aarch64).
 *
 * On the PC, Stage 2 asks the BIOS for the memory map and the screen and writes boot_info.
 * The Pi has no BIOS and our kernel is loaded directly by the firmware, so this file does
 * that job itself (asking the GPU firmware through the mailbox), then calls kernel_main
 * exactly like x86's entry.asm does.
 * The firmware also hands over a "device tree", a description of the board (which devices,
 * at which addresses). We only check one thing in it: whether the board has a PCIe controller
 * (a real Pi 4 does; QEMU's raspi4b has none, and gives no device tree).
 */
#include "arch.h"
#include "aarch64.h"
#include "string.h"

const char arch_name[] = "aarch64, Pi 4";

_Noreturn void arch_boot(uint64_t device_tree);     /* Called from entry.S */

/* Flattened device tree (devicetree.org specification 0.4, chapter 5): a big-endian header
 * (magic number, total size), then the nodes. Each node has a "compatible" text naming the
 * hardware; the Pi 4's PCIe controller is "brcm,bcm2711-pcie". */
#define DT_MAGIC        0xD00DFEED
#define DT_SIZE         4                       /* Header: offset of the total size */
#define PCIE_COMPATIBLE "brcm,bcm2711-pcie"

bool board_has_pcie;

static uint32_t big_endian32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

/* Whether the text appears anywhere in the device tree (simpler than walking its nodes). */
static bool device_tree_mentions(uint64_t address, const char *text)
{
    const uint8_t *tree = (const uint8_t *)address;
    if (!address || big_endian32(tree) != DT_MAGIC)
        return false;
    uint32_t size = big_endian32(tree + DT_SIZE), n = strlen(text);
    for (uint32_t i = 0; i + n <= size; i++)
        if (memcmp(tree + i, text, n) == 0)
            return true;
    return false;
}

/* boot_info ends in a flexible array: the one memory region follows it directly. */
static struct {
    struct boot_info info;
    struct mem_region region;
} boot;
_Static_assert(__builtin_offsetof(__typeof__(boot), region) == __builtin_offsetof(struct boot_info, mem_map),
               "the region is mem_map[0]");

void arch_boot(uint64_t device_tree)
{
    /* Now, before the kernel hands out the memory the tree is in */
    board_has_pcie = device_tree_mentions(device_tree, PCIE_COMPATIBLE);
    boot.info.magic = BOOT_INFO_MAGIC;
    boot.info.version = BOOT_INFO_VERSION;
    mailbox_boot_info(&boot.info, &boot.region);
    kernel_main(&boot.info);
}
