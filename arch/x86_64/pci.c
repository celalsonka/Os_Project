/*
 * pci.c — Finds the USB (xHCI) controller on the PC's PCI bus.
 *
 * Every PCI device function has 256 bytes of configuration registers (vendor/device id,
 * class, base address registers...). The PC reaches them through two I/O ports: write the
 * address of a 32-bit register to CONFIG_ADDRESS, then read or write it at CONFIG_DATA
 * ("configuration mechanism #1"). The BIOS has already given every device its addresses, so
 * the controller's registers are where its first base address register (BAR0) says.
 * Source: OSDev "PCI" (Configuration Space Access Mechanism #1, header layout).
 */
#include "arch.h"
#include "x86_64.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC
#define PCI_ENABLE         0x80000000u  /* Bit 31: this is a configuration access */
#define PCI_OFFSET_MASK    0xFC         /* Registers are 32-bit aligned */

#define PCI_BUSES           256
#define PCI_SLOTS           32
#define PCI_FUNCS           8
#define PCI_ID              0x00        /* Vendor id (low 16 bits); 0xFFFF = no device */
#define PCI_COMMAND         0x04
#define PCI_CLASS           0x08        /* class << 24 | subclass << 16 | interface << 8 */
#define PCI_HEADER          0x0C        /* Header type in bits 16-23 */
#define PCI_BAR0            0x10
#define PCI_BAR1            0x14
#define PCI_NO_VENDOR       0xFFFF
#define PCI_MULTIFUNCTION   (1u << 23)  /* Header type bit 7: functions 1-7 may exist */
#define PCI_CLASS_XHCI      0x0C0330    /* Serial bus / USB / xHCI */
#define PCI_MEMORY_ENABLE   (1u << 1)   /* Command: decode the device's memory window */
#define PCI_BUS_MASTER      (1u << 2)   /* Command: the device may access RAM (DMA) */
#define PCI_BAR_64BIT       0x4         /* BAR bits 1-2 = 2: a 64-bit address, upper half in BAR1 */
#define PCI_BAR_TYPE_MASK   0x6
#define PCI_BAR_ADDR_MASK   0xFFFFFFF0u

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

static uint32_t pci_read(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset)
{
    select_register(bus, slot, func, offset);
    return inl(PCI_CONFIG_DATA);
}

static void pci_write(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset, uint32_t value)
{
    select_register(bus, slot, func, offset);
    outl(PCI_CONFIG_DATA, value);
}

/* Tries every bus / slot / function; the first xHCI controller gets its memory window and
 * DMA switched on. */
uint64_t arch_xhci_base(void)
{
    for (uint32_t bus = 0; bus < PCI_BUSES; bus++)
        for (uint32_t slot = 0; slot < PCI_SLOTS; slot++)
            for (uint32_t func = 0; func < PCI_FUNCS; func++) {
                if ((pci_read(bus, slot, func, PCI_ID) & 0xFFFF) == PCI_NO_VENDOR) {
                    if (func == 0)
                        break;
                    continue;
                }
                if (pci_read(bus, slot, func, PCI_CLASS) >> 8 == PCI_CLASS_XHCI) {
                    uint32_t bar = pci_read(bus, slot, func, PCI_BAR0);
                    uint64_t addr = bar & PCI_BAR_ADDR_MASK;
                    if ((bar & PCI_BAR_TYPE_MASK) == PCI_BAR_64BIT)
                        addr |= (uint64_t)pci_read(bus, slot, func, PCI_BAR1) << 32;
                    uint32_t cmd = pci_read(bus, slot, func, PCI_COMMAND);
                    pci_write(bus, slot, func, PCI_COMMAND, cmd | PCI_MEMORY_ENABLE | PCI_BUS_MASTER);
                    return addr;
                }
                if (func == 0 && !(pci_read(bus, slot, 0, PCI_HEADER) & PCI_MULTIFUNCTION))
                    break;
            }
    return 0;
}
