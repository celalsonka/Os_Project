/*
 * pci.c — PCI configuration space access on the PC: "configuration mechanism #1".
 *
 * Every PCI device function has 256 bytes of configuration registers (vendor/device id,
 * class, base address registers...). The PC reaches them through two I/O ports: write the
 * address of a 32-bit register to CONFIG_ADDRESS, then read or write it at CONFIG_DATA.
 * Source: OSDev "PCI" (Configuration Space Access Mechanism #1).
 */
#include "arch.h"
#include "x86_64.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC
#define PCI_ENABLE         0x80000000u  /* Bit 31: this is a configuration access */
#define PCI_OFFSET_MASK    0xFC         /* Registers are 32-bit aligned */

/* 32-bit port I/O (only PCI needs it; x86_64.h has the 8-bit versions). */
static void outl(uint16_t port, uint32_t value)
{
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static uint32_t inl(uint16_t port)
{
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void select_register(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset)
{
    outl(PCI_CONFIG_ADDRESS, PCI_ENABLE | bus << 16 | slot << 11 | func << 8 |
                             (offset & PCI_OFFSET_MASK));
}

uint32_t arch_pci_read(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset)
{
    select_register(bus, slot, func, offset);
    return inl(PCI_CONFIG_DATA);
}

void arch_pci_write(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset, uint32_t value)
{
    select_register(bus, slot, func, offset);
    outl(PCI_CONFIG_DATA, value);
}
