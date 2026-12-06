/*
 * pci.c — PCI configuration space on the Pi 4: not supported yet, so no devices are found.
 *
 * The Pi 4's USB ports are behind a PCIe bus: the BCM2711's PCIe controller connects the
 * VL805 chip, an xHCI USB controller. Reaching it needs that PCIe controller set up first
 * (link training, address windows), and the VL805 firmware loaded via the mailbox. Until
 * that is written, every device reads as missing, and the USB driver (kernel/usb.c) finds no
 * controller. The keyboard on the Pi is the serial port meanwhile.
 */
#include "arch.h"

#define PCI_NO_DEVICE 0xFFFFFFFFu       /* What a missing device reads as */

uint32_t arch_pci_read(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset)
{
    (void)bus, (void)slot, (void)func, (void)offset;
    return PCI_NO_DEVICE;
}

void arch_pci_write(uint32_t bus, uint32_t slot, uint32_t func, uint32_t offset, uint32_t value)
{
    (void)bus, (void)slot, (void)func, (void)offset, (void)value;
}
