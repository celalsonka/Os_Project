/*
 * pci.c — The Pi 4's PCI Express bus and the VL805 USB controller on it.
 *
 * The Pi 4's USB sockets belong to a separate chip, the VL805 (an xHCI controller), connected
 * to the BCM2711 by PCI Express (PCIe). On the PC the firmware sets PCI up before the OS
 * starts; on the Pi nobody does, so this file does it:
 *   1. reset the BCM2711's PCIe controller (the "root complex", RC) and the VL805, then wait
 *      for the link between them to come up;
 *   2. open two address windows: CPU addresses from 0x6_0000_0000 reach the PCIe bus
 *      (outbound: our accesses to the VL805's registers), and PCIe addresses 0 - 4 GiB reach RAM
 *      (inbound: the VL805 reading and writing its rings in RAM, DMA);
 *   3. present the RC as a PCI-to-PCI bridge (bus 0) to bus 1, where the VL805 is;
 *   4. ask the GPU firmware to load the VL805's own program (mailbox);
 *   5. give the VL805 its register address (BAR0) and switch on its memory decoding and DMA.
 * The PCIe controller does not see the CPU's caches, hence MAP_DMA for usb.c's memory.
 * Sources: the BCM2711 datasheet does not describe the PCIe controller. Register names and the
 * bring-up order follow the Linux driver drivers/pci/controller/pcie-brcmstb.c (5.10), the
 * window addresses the Raspberry Pi device tree (bcm2711-rpi-4-b: "ranges", "dma-ranges");
 * bridge header layout: PCI-to-PCI Bridge Architecture Specification 1.2, chapter 3.
 */
#include "arch.h"
#include "aarch64.h"
#include "kprintf.h"

#define PCIE_BASE           0xFD500000ULL   /* Device tree: pcie@7d500000 */
#define PCIE_SIZE           0x9310

/* The RC's registers. Its own PCI header (bus 0, slot 0) is at offset 0. */
#define RC_ENDIAN           0x0188      /* VENDOR_SPECIFIC_REG1 */
#define   ENDIAN_BAR2_MASK  0xC         /* Inbound window byte order: 0 = little endian */
#define RC_CLASS            0x043C      /* PRIV1_ID_VAL3: the class code the RC reports */
#define   CLASS_MASK        0xFFFFFF
#define MISC_CTRL           0x4008
#define   CTRL_SCB_ACCESS   (1u << 12)  /* The bus to RAM ("SCB") may be used */
#define   CTRL_CFG_READ_UR  (1u << 13)  /* A missing device reads as 0xFFFFFFFF, not an error */
#define   CTRL_BURST_MASK   (3u << 20)  /* Burst size; 0 = 128 bytes on the BCM2711 */
#define   CTRL_SCB_SIZE_SHIFT 27        /* Size of the RAM reachable inbound (encoded) */
#define   CTRL_SCB_SIZE_MASK (0x1Fu << CTRL_SCB_SIZE_SHIFT)
#define WIN0_PCI_LO         0x400C      /* Outbound window 0: its PCIe address */
#define WIN0_PCI_HI         0x4010
#define RC_BAR1_CONFIG      0x402C      /* Inbound windows; 1 and 3 are not used */
#define RC_BAR2_CONFIG_LO   0x4034      /* Inbound window 2: PCIe address | encoded size */
#define RC_BAR2_CONFIG_HI   0x4038
#define RC_BAR3_CONFIG      0x403C
#define   BAR_SIZE_MASK     0x1F        /* 0 = window off */
#define PCIE_STATUS         0x4068
#define   STATUS_LINK       (3u << 4)   /* Physical link up (4) and data link active (5) */
#define   STATUS_RC_MODE    (1u << 7)   /* The controller is the root (not a device) */
#define WIN0_BASE_LIMIT     0x4070      /* Its CPU address range in MiB: low 12 bits of the */
#define   WIN_BASE_SHIFT    4           /* first MiB in bits 4-15, of the last in 20-31, */
#define   WIN_LIMIT_SHIFT   20
#define   WIN_MB_LOW_MASK   0xFFF
#define   WIN_MB_HIGH_SHIFT 12
#define WIN0_BASE_HI        0x4080      /* ... and the bits above those 12 */
#define WIN0_LIMIT_HI       0x4084
#define HARD_DEBUG          0x4204
#define   DEBUG_CLKREQ      (1u << 1)   /* Clock follows the device's CLKREQ# (power saving) */
#define   DEBUG_SERDES_OFF  (1u << 27)  /* The link's transceiver (SerDes) is powered down */
#define CFG_DATA            0x8000      /* The configuration space of the device chosen by */
#define CFG_INDEX           0x9000      /* CFG_INDEX = bus << 20 | slot << 15 | function << 12 */
#define SW_INIT             0x9210      /* RGR1_SW_INIT_1 */
#define   INIT_PERST        (1u << 0)   /* PERST#, the PCIe reset signal: the VL805 is held */
#define   INIT_BRIDGE       (1u << 1)   /* The controller itself is held in reset */

/* Windows (device tree): CPU 0x6_0000_0000 = PCIe 0xF8000000, 64 MiB; PCIe 0 = RAM 0. */
#define CPU_WINDOW          0x600000000ULL
#define PCI_WINDOW          0xF8000000u
#define WINDOW_SIZE         0x4000000u
#define MIB_SHIFT           20
#define DMA_SIZE_LOG2       32          /* 4 GiB; encoded as log2 - 15 (pcie-brcmstb.c) */
#define SIZE_CODE(log2)     ((log2) - 15)

/* PCI headers */
#define PCI_COMMAND         0x04
#define PCI_CLASS           0x08        /* class << 24 | subclass << 16 | interface << 8 */
#define PCI_BAR0            0x10
#define PCI_BAR1            0x14
#define PCI_BUS_NUMBERS     0x18        /* Bridge: primary | secondary << 8 | subordinate << 16 */
#define PCI_MEMORY_WINDOW   0x20        /* Bridge: base | limit << 16, both address >> 16 */
#define PCI_WINDOW_MASK     0xFFF0      /* (1 MiB units: the low 4 bits are not used) */
#define PCI_MEMORY_ENABLE   (1u << 1)
#define PCI_BUS_MASTER      (1u << 2)   /* May access RAM (DMA) */
#define PCI_CLASS_BRIDGE    0x060400
#define PCI_CLASS_XHCI      0x0C0330
#define VL805_VERSION       0x50        /* Its firmware version; 0 = none loaded (Linux) */
#define XHCI_BUS            1           /* The VL805: bus 1, slot 0, function 0 */
#define XHCI_ADDRESS        (XHCI_BUS << 20)

#define RESET_MS            1           /* Linux waits 100-200 us */
#define LINK_MS             100

static uint32_t reg(uint32_t offset) { return mmio_read(PCIE_BASE + offset); }
static void set_reg(uint32_t offset, uint32_t value) { mmio_write(PCIE_BASE + offset, value); }

static void change_reg(uint32_t offset, uint32_t clear, uint32_t set)
{
    set_reg(offset, (reg(offset) & ~clear) | set);
}

static void wait_ms(uint32_t ms)
{
    uint64_t until = deadline(ms);
    while (!past(until))
        ;
}

static bool link_up(void) { return (reg(PCIE_STATUS) & STATUS_LINK) == STATUS_LINK; }

/* A register of the VL805's PCI header. */
static uint64_t xhci_config(uint32_t offset)
{
    set_reg(CFG_INDEX, XHCI_ADDRESS);
    return PCIE_BASE + CFG_DATA + offset;
}

static bool start_link(void)
{
    /* 1. Reset the controller and the VL805; power the transceiver up */
    change_reg(SW_INIT, 0, INIT_BRIDGE | INIT_PERST);
    wait_ms(RESET_MS);
    change_reg(SW_INIT, INIT_BRIDGE, 0);
    change_reg(HARD_DEBUG, DEBUG_SERDES_OFF, 0);
    wait_ms(RESET_MS);

    /* 2a. Inbound: PCIe addresses 0 - 4 GiB are RAM 0 - 4 GiB */
    change_reg(MISC_CTRL, CTRL_BURST_MASK | CTRL_SCB_SIZE_MASK, CTRL_SCB_ACCESS |
               CTRL_CFG_READ_UR | SIZE_CODE(DMA_SIZE_LOG2) << CTRL_SCB_SIZE_SHIFT);
    set_reg(RC_BAR2_CONFIG_LO, SIZE_CODE(DMA_SIZE_LOG2));
    set_reg(RC_BAR2_CONFIG_HI, 0);
    change_reg(RC_BAR1_CONFIG, BAR_SIZE_MASK, 0);
    change_reg(RC_BAR3_CONFIG, BAR_SIZE_MASK, 0);

    /* Let the VL805 out of reset; the link trains by itself */
    change_reg(SW_INIT, INIT_PERST, 0);
    uint64_t until = deadline(LINK_MS);
    while (!link_up() && !past(until))
        ;
    if (!link_up() || !(reg(PCIE_STATUS) & STATUS_RC_MODE))
        return false;

    /* 2b. Outbound: CPU_WINDOW.. is PCI_WINDOW.. on the bus */
    uint64_t first_mib = CPU_WINDOW >> MIB_SHIFT, last_mib = (CPU_WINDOW + WINDOW_SIZE - 1) >> MIB_SHIFT;
    set_reg(WIN0_PCI_LO, PCI_WINDOW);
    set_reg(WIN0_PCI_HI, 0);
    set_reg(WIN0_BASE_LIMIT, (first_mib & WIN_MB_LOW_MASK) << WIN_BASE_SHIFT |
                             (last_mib & WIN_MB_LOW_MASK) << WIN_LIMIT_SHIFT);
    set_reg(WIN0_BASE_HI, first_mib >> WIN_MB_HIGH_SHIFT);
    set_reg(WIN0_LIMIT_HI, last_mib >> WIN_MB_HIGH_SHIFT);

    /* 3. The RC as a bridge: bus 0 -> bus 1, passing the outbound window on */
    change_reg(RC_CLASS, CLASS_MASK, PCI_CLASS_BRIDGE);
    change_reg(RC_ENDIAN, ENDIAN_BAR2_MASK, 0);
    change_reg(HARD_DEBUG, 0, DEBUG_CLKREQ);
    set_reg(PCI_BUS_NUMBERS, 0 | XHCI_BUS << 8 | XHCI_BUS << 16);
    set_reg(PCI_MEMORY_WINDOW, (PCI_WINDOW >> 16 & PCI_WINDOW_MASK) |
                               ((PCI_WINDOW + WINDOW_SIZE - 1) >> 16 & PCI_WINDOW_MASK) << 16);
    set_reg(PCI_COMMAND, PCI_MEMORY_ENABLE | PCI_BUS_MASTER);
    return true;
}

uint64_t arch_xhci_base(void)
{
    if (!board_has_pcie)
        return 0;
    for (uint64_t p = PCIE_BASE; p < PCIE_BASE + PCIE_SIZE; p += PAGE_SIZE)
        if (!arch_map(0, p, p, MAP_WRITE | MAP_DEVICE))
            return 0;
    if (!start_link()) {
        kprintf("PCIe: no link to the USB chip\n");
        return 0;
    }
    if (mmio_read(xhci_config(PCI_CLASS)) >> 8 != PCI_CLASS_XHCI) {
        kprintf("PCIe: no USB controller on bus 1\n");
        return 0;
    }
    /* 4. The VL805's program; then 5. its registers at PCI_WINDOW = CPU_WINDOW */
    if (!mmio_read(xhci_config(VL805_VERSION)) && !mailbox_notify_xhci_reset(XHCI_ADDRESS))
        kprintf("PCIe: the firmware did not load the VL805's program\n");
    kprintf("PCIe: link up, VL805 firmware version 0x%x\n", mmio_read(xhci_config(VL805_VERSION)));
    mmio_write(xhci_config(PCI_BAR0), PCI_WINDOW);
    mmio_write(xhci_config(PCI_BAR1), 0);
    mmio_write(xhci_config(PCI_COMMAND), PCI_MEMORY_ENABLE | PCI_BUS_MASTER);
    return CPU_WINDOW;
}
