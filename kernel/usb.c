/*
 * usb.c — USB keyboard: the xHCI controller, setting up the keyboard, and its key reports.
 *
 * USB is a bus the host controls: a device only answers. The host controller (here xHCI, the
 * controller of USB 3 and of most PCs since ~2012) does the transfers on its own; software
 * puts "TRBs" (Transfer Request Blocks, 16 bytes each) on rings in memory, rings a "doorbell"
 * register, and the controller writes its answers as event TRBs on the event ring.
 * Rings work with a "cycle bit": the producer writes TRBs with its current cycle value; the
 * consumer knows a TRB is new when the bit matches. At the end of a ring a "link" TRB jumps
 * back to the start and the value flips, so old TRBs no longer match.
 *
 * Steps: find the controller on PCI -> reset it -> give it its rings and tables -> for each
 * port with a device: reset the port, "Enable Slot" (the controller's record of the device),
 * "Address Device" (gives the device its address) -> read the configuration descriptor to
 * find a boot keyboard and its interrupt endpoint -> choose the configuration, ask for the
 * simple "boot protocol" report -> "Configure Endpoint" -> queue a report request.
 * Boot keyboard report, 8 bytes: modifier bits, 0, then up to 6 keys held down (HID usage
 * codes). A key is new when it was not in the previous report; it is converted to a key
 * number and goes through the same Turkish Q layout as the PS/2 keyboard (keymap.c).
 *
 * Simplifications: only the first keyboard is used; no interrupts, the event ring is polled
 * on every timer tick (100 Hz: at most 10 ms delay); no key repeat; no hubs, the keyboard must
 * be on a port of the computer itself. Memory from the PMM is identity mapped, so its
 * virtual address is also the physical address the controller needs.
 * Sources: xHCI specification rev. 1.2 (chapters 4 and 5, 6.2 contexts, 6.4 TRBs); USB 2.0
 * specification chapter 9 (requests, descriptors); USB HID 1.11 (appendix B boot keyboard,
 * SET_PROTOCOL) and HID Usage Tables (chapter 10, keyboard usages); OSDev "PCI", "xHCI".
 */
#include <stdbool.h>

#include "arch.h"
#include "keymap.h"
#include "kprintf.h"
#include "pmm.h"
#include "string.h"
#include "usb.h"

/* ---- PCI ---- */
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

/* ---- xHCI registers: capability registers at the start of BAR0 ---- */
#define CAP_LENGTH          0x00        /* 8-bit: where the operational registers start */
#define CAP_HCSPARAMS1      0x04        /* MaxSlots bits 0-7, MaxPorts bits 24-31 */
#define CAP_HCSPARAMS2      0x08        /* Scratchpad buffer count: bits 27-31 + 21-25 (high) */
#define CAP_HCCPARAMS1      0x10        /* CSZ bit 2: 64-byte contexts; xECP bits 16-31 */
#define CAP_DBOFF           0x14        /* Doorbell array offset */
#define CAP_RTSOFF          0x18        /* Runtime registers offset */
#define HCC_CSZ             (1u << 2)
/* Operational registers */
#define OP_USBCMD           0x00
#define OP_USBSTS           0x04
#define OP_CRCR             0x18        /* Command ring address | its cycle bit */
#define OP_DCBAAP           0x30        /* Device context base address array */
#define OP_CONFIG           0x38        /* Number of device slots in use */
#define OP_PORTSC(n)        (0x400 + 0x10 * (n))   /* Port n (0-based) status and control */
#define CMD_RUN             (1u << 0)
#define CMD_RESET           (1u << 1)
#define STS_HALTED          (1u << 0)
#define STS_NOT_READY       (1u << 11)
#define PORT_CONNECTED      (1u << 0)
#define PORT_ENABLED        (1u << 1)
#define PORT_RESET          (1u << 4)
#define PORT_POWER          (1u << 9)
#define PORT_SPEED_SHIFT    10
#define PORT_SPEED_MASK     0xF
#define PORT_RESET_CHANGE   (1u << 21)
#define PORT_CHANGE_BITS    0x00FE0000u /* Bits 17-23: "changed" flags, cleared by writing 1 */
/* Runtime registers: interrupter 0 (its event ring) */
#define RT_ERSTSZ           0x28        /* Event ring segment table size */
#define RT_ERSTBA           0x30        /* Event ring segment table address */
#define RT_ERDP             0x38        /* Event ring dequeue pointer */
#define ERDP_BUSY           (1u << 3)   /* "Event handler busy", cleared by writing 1 */
/* Extended capability "USB legacy support": the BIOS hands the controller over */
#define XECP_SHIFT          16
#define XECP_ID_LEGACY      1
#define LEGACY_BIOS_OWNED   (1u << 16)
#define LEGACY_OS_OWNED     (1u << 24)

/* ---- TRBs ---- */
#define TRB_CYCLE           (1u << 0)
#define TRB_TOGGLE_CYCLE    (1u << 1)   /* Link TRB: flip the cycle value */
#define TRB_IOC             (1u << 5)   /* Interrupt on completion: write an event */
#define TRB_IMMEDIATE       (1u << 6)   /* The data is in the TRB itself (setup packet) */
#define TRB_TYPE(t)         ((uint32_t)(t) << 10)
#define TRB_TYPE_OF(c)      (((c) >> 10) & 0x3F)
#define TRB_IN              (1u << 16)  /* Data / status stage direction: device to host */
#define TRB_TRANSFER_IN     (3u << 16)  /* Setup stage: an IN data stage follows */
#define TRB_SLOT(s)         ((uint32_t)(s) << 24)
#define TRB_NORMAL          1
#define TRB_SETUP           2
#define TRB_DATA            3
#define TRB_STATUS          4
#define TRB_LINK            6
#define TRB_ENABLE_SLOT     9
#define TRB_ADDRESS_DEVICE  11
#define TRB_CONFIGURE_EP    12
#define TRB_TRANSFER_EVENT  32
#define TRB_COMMAND_DONE    33
#define CODE_SUCCESS        1           /* Completion codes (event status bits 24-31) */
#define CODE_SHORT_PACKET   13
#define RING_TRBS           (PAGE_SIZE / 16)   /* One page per ring, the last TRB is the link */

/* ---- Contexts: the controller's record of a device (slot) and its endpoints ---- */
#define SLOT_SPEED_SHIFT    20
#define SLOT_ENTRIES_SHIFT  27          /* Number of the last valid endpoint context */
#define SLOT_PORT_SHIFT     16
#define EP_ERRORS           (3u << 1)   /* Retry a failing transfer 3 times */
#define EP_TYPE_SHIFT       3
#define EP_TYPE_CONTROL     4
#define EP_TYPE_INTERRUPT_IN 7
#define EP_INTERVAL_SHIFT   16
#define EP_MAX_PACKET_SHIFT 16
#define EP_DEQUEUE_CYCLE    1
#define EP0_ID              1           /* Endpoint ids (DCI): 1 = control endpoint 0, */
                                        /* 2n + 1 = endpoint n IN */
#define SPEED_FULL          1           /* Port speeds (xHCI protocol speed ids) */
#define SPEED_LOW           2
#define SPEED_HIGH          3
#define MAX_PACKET_LOW_FULL 8           /* Control endpoint packet size by speed (USB 2.0 5.5.3) */
#define MAX_PACKET_HIGH     64
#define MAX_PACKET_SUPER    512
#define INTERVAL_FRAMES_SHIFT 3         /* 1 ms frame = 8 x 125 us, the xHCI interval unit */

/* ---- USB requests and descriptors ---- */
#define REQ_GET_DESCRIPTOR  6
#define REQ_SET_CONFIG      9
#define REQ_SET_PROTOCOL    0x0B
#define TYPE_IN_STANDARD    0x80        /* bmRequestType: device to host, standard, device */
#define TYPE_OUT_STANDARD   0x00
#define TYPE_OUT_INTERFACE  0x21        /* host to device, class request, interface */
#define DESC_CONFIG         2
#define DESC_INTERFACE      4
#define DESC_ENDPOINT       5
#define CONFIG_HEADER_SIZE  9
#define HID_CLASS           3
#define HID_BOOT_SUBCLASS   1
#define HID_KEYBOARD        1
#define HID_BOOT_PROTOCOL   0
#define EP_DIR_IN           0x80        /* Endpoint address bit 7 */
#define EP_NUMBER_MASK      0x0F
#define EP_ATTR_INTERRUPT   3
#define EP_ATTR_MASK        3

/* ---- Boot keyboard report ---- */
#define REPORT_SIZE         8
#define REPORT_FIRST_KEY    2
#define USAGE_ROLLOVER      0x01        /* "Too many keys held": the report has no keys */
#define USAGE_CAPS_LOCK     0x39
#define MOD_BITS_CTRL       0x11        /* Left Ctrl (bit 0), right Ctrl (bit 4) */
#define MOD_BITS_SHIFT      0x22        /* Left Shift (bit 1), right Shift (bit 5) */
#define MOD_BITS_ALTGR      0x40        /* Right Alt (bit 6) */

#define SPIN_LIMIT          10000000    /* Polls before giving up on the controller */

struct trb {
    uint64_t param;
    uint32_t status;
    uint32_t control;
};

struct ring {
    volatile struct trb *trbs;
    uint32_t index;
    uint32_t cycle;
};

/* HID usage (keyboard page) -> key number of keymap.c. 0 = not used. */
static const uint8_t usage_to_key[] = {
    [0x04] = 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, /* a-l */
    0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, /* m-z */
    [0x1E] = 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,     /* 1 ... 0 */
    [0x28] = 0x1C, 0x01, 0x0E, 0x0F, 0x39,          /* Enter, Esc, Backspace, Tab, Space */
    [0x2D] = 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B,    /* - = [ ] \ and the non-US # key */
    [0x33] = 0x27, 0x28, 0x29, 0x33, 0x34, 0x35,    /* ; ' ` , . / */
    [0x4F] = 0x4D, 0x4B, 0x50, 0x48,                /* Arrows right, left, down, up = keypad 6 4 2 8 */
    [0x55] = 0x37, [0x58] = 0x1C, [0x64] = 0x56,    /* Keypad *, keypad Enter, the < > key */
};

/* Bits of the report's modifier byte -> key numbers: left Ctrl, Shift, Alt, GUI, then the
 * right ones. 0 = not passed on. */
static const uint8_t modifier_key[8] = { 0x1D, 0x2A, 0x38, 0, 0x1D, 0x36, 0x38, 0 };

static uint64_t base, op, runtime, doorbells;   /* Register blocks (identity mapped) */
static uint32_t context_size;                   /* 32 or 64 bytes */
static uint64_t *dcbaa;                         /* Device context base address array */
static struct ring command_ring, ep0_ring, key_ring;
static volatile struct trb *events;             /* The event ring (one page) */
static uint32_t event_index, event_cycle;
static uint8_t *dma;                            /* A page for descriptors and reports */
static uint8_t *report;                         /* Where the controller writes key reports */
static uint8_t previous[REPORT_SIZE];
static uint32_t key_slot, key_endpoint;         /* 0 = no keyboard */
static bool caps_lock;

static uint32_t rd(uint64_t addr) { return *(volatile uint32_t *)addr; }
static void wr(uint32_t value, uint64_t addr) { *(volatile uint32_t *)addr = value; }

/* 64-bit registers are written as two halves, low first. */
static void wr64(uint64_t value, uint64_t addr)
{
    wr((uint32_t)value, addr);
    wr((uint32_t)(value >> 32), addr + 4);
}

/* Our writes to rings and contexts must reach memory before the controller is told. */
static void barrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

static void *new_page(void)
{
    return (void *)pmm_alloc();                 /* Zeroed; 0 if memory is full */
}

static bool wait_until(uint64_t addr, uint32_t mask, uint32_t value)
{
    for (long i = 0; i < SPIN_LIMIT; i++)
        if ((rd(addr) & mask) == value)
            return true;
    return false;
}

/* ---- Rings ---- */

static bool ring_init(struct ring *r)
{
    r->trbs = new_page();
    if (!r->trbs)
        return false;
    r->index = 0;
    r->cycle = 1;
    r->trbs[RING_TRBS - 1].param = (uint64_t)r->trbs;   /* The link back to the start */
    return true;
}

/* Puts a TRB on the ring with the current cycle bit (written last: then it is complete). */
static void ring_push(struct ring *r, uint64_t param, uint32_t status, uint32_t control)
{
    volatile struct trb *t = &r->trbs[r->index];
    t->param = param;
    t->status = status;
    barrier();
    t->control = control | r->cycle;
    if (++r->index == RING_TRBS - 1) {          /* Hand over the link TRB, flip the cycle */
        r->trbs[r->index].control = TRB_TYPE(TRB_LINK) | TRB_TOGGLE_CYCLE | r->cycle;
        r->index = 0;
        r->cycle ^= 1;
    }
}

/* The next event the controller wrote, or false. Tells the controller it was consumed. */
static bool next_event(struct trb *e)
{
    volatile struct trb *t = &events[event_index];
    if ((t->control & TRB_CYCLE) != event_cycle)
        return false;
    e->param = t->param;
    e->status = t->status;
    e->control = t->control;
    if (++event_index == RING_TRBS) {           /* The event ring has no link TRB */
        event_index = 0;
        event_cycle ^= 1;
    }
    wr64((uint64_t)&events[event_index] | ERDP_BUSY, runtime + RT_ERDP);
    return true;
}

/* Waits for an event of the given type (others, e.g. port changes, are skipped). */
static bool wait_event(uint32_t type, struct trb *e)
{
    for (long i = 0; i < SPIN_LIMIT; i++)
        if (next_event(e) && TRB_TYPE_OF(e->control) == type)
            return true;
    return false;
}

static uint32_t completion_code(const struct trb *e) { return e->status >> 24; }

/* Runs a command; returns the slot id of its completion event, or 0 on failure. */
static uint32_t command(uint64_t param, uint32_t control)
{
    ring_push(&command_ring, param, 0, control);
    barrier();
    wr(0, doorbells);                           /* Doorbell 0: the command ring */
    struct trb e;
    if (!wait_event(TRB_COMMAND_DONE, &e) || completion_code(&e) != CODE_SUCCESS)
        return 0;
    return e.control >> 24;
}

/* A control transfer on endpoint 0 (USB 2.0 9.3): setup packet, optional IN data into dma,
 * status. */
static bool control(uint32_t slot, uint8_t type, uint8_t request, uint16_t value,
                    uint16_t index, uint16_t length)
{
    uint64_t setup = type | (uint64_t)request << 8 | (uint64_t)value << 16 |
                     (uint64_t)index << 32 | (uint64_t)length << 48;
    ring_push(&ep0_ring, setup, 8, TRB_TYPE(TRB_SETUP) | TRB_IMMEDIATE |
                                   (length ? TRB_TRANSFER_IN : 0));
    if (length)
        ring_push(&ep0_ring, (uint64_t)dma, length, TRB_TYPE(TRB_DATA) | TRB_IN);
    /* The status stage goes the other way than the data (IN when there is no data). */
    ring_push(&ep0_ring, 0, 0, TRB_TYPE(TRB_STATUS) | TRB_IOC | (length ? 0 : TRB_IN));
    barrier();
    wr(EP0_ID, doorbells + 4 * slot);
    struct trb e;
    return wait_event(TRB_TRANSFER_EVENT, &e) &&
           (completion_code(&e) == CODE_SUCCESS || completion_code(&e) == CODE_SHORT_PACKET);
}

/* Context i of an input context: 0 = input control, 1 = slot, 1 + id = endpoint id. */
static uint32_t *context(void *input, uint32_t i)
{
    return (uint32_t *)((uint8_t *)input + i * context_size);
}

/* Asks the keyboard for one report (8 bytes into "report"). */
static void request_report(void)
{
    ring_push(&key_ring, (uint64_t)report, REPORT_SIZE, TRB_TYPE(TRB_NORMAL) | TRB_IOC);
    barrier();
    wr(key_endpoint, doorbells + 4 * key_slot);
}

/* ---- Controller ---- */

static uint64_t find_controller(void)
{
    for (uint32_t bus = 0; bus < PCI_BUSES; bus++)
        for (uint32_t slot = 0; slot < PCI_SLOTS; slot++)
            for (uint32_t func = 0; func < PCI_FUNCS; func++) {
                if ((arch_pci_read(bus, slot, func, PCI_ID) & 0xFFFF) == PCI_NO_VENDOR) {
                    if (func == 0)
                        break;
                    continue;
                }
                if (arch_pci_read(bus, slot, func, PCI_CLASS) >> 8 == PCI_CLASS_XHCI) {
                    uint32_t bar = arch_pci_read(bus, slot, func, PCI_BAR0);
                    uint64_t addr = bar & PCI_BAR_ADDR_MASK;
                    if ((bar & PCI_BAR_TYPE_MASK) == PCI_BAR_64BIT)
                        addr |= (uint64_t)arch_pci_read(bus, slot, func, PCI_BAR1) << 32;
                    uint32_t cmd = arch_pci_read(bus, slot, func, PCI_COMMAND);
                    arch_pci_write(bus, slot, func, PCI_COMMAND,
                                   cmd | PCI_MEMORY_ENABLE | PCI_BUS_MASTER);
                    return addr;
                }
                if (func == 0 && !(arch_pci_read(bus, slot, 0, PCI_HEADER) & PCI_MULTIFUNCTION))
                    break;
            }
    return 0;
}

static bool map_registers(uint64_t from, uint64_t to)
{
    for (uint64_t p = from & ~(uint64_t)(PAGE_SIZE - 1); p < to; p += PAGE_SIZE)
        if (!arch_map(0, p, p, MAP_WRITE | MAP_DEVICE))
            return false;
    return true;
}

/* The BIOS may be using the controller itself (for a USB keyboard in its menus): ask it to
 * let go (xHCI 7.1.1). */
static void take_from_bios(void)
{
    uint32_t offset = (rd(base + CAP_HCCPARAMS1) >> XECP_SHIFT) * 4;
    while (offset) {
        uint64_t cap = base + offset;
        uint32_t value = rd(cap);
        if ((value & 0xFF) == XECP_ID_LEGACY) {
            wr(value | LEGACY_OS_OWNED, cap);
            wait_until(cap, LEGACY_BIOS_OWNED, 0);
            return;
        }
        uint32_t next = (value >> 8) & 0xFF;    /* In 32-bit words; 0 = last */
        offset = next ? offset + next * 4 : 0;
    }
}

static bool controller_init(uint32_t *ports)
{
    uint32_t params1 = rd(base + CAP_HCSPARAMS1);
    uint32_t params2 = rd(base + CAP_HCSPARAMS2);
    uint32_t slots = params1 & 0xFF;
    *ports = params1 >> 24;
    op = base + (rd(base + CAP_LENGTH) & 0xFF);
    runtime = base + (rd(base + CAP_RTSOFF) & ~0x1Fu);
    doorbells = base + (rd(base + CAP_DBOFF) & ~0x3u);
    context_size = rd(base + CAP_HCCPARAMS1) & HCC_CSZ ? 64 : 32;
    /* Map the rest of the registers we use: ports, interrupter 0, doorbells */
    uint64_t end = op + OP_PORTSC(*ports);
    if (runtime + RT_ERDP + 8 > end)
        end = runtime + RT_ERDP + 8;
    if (doorbells + 4 * (slots + 1) > end)
        end = doorbells + 4 * (slots + 1);
    if (!map_registers(base + PAGE_SIZE, end))
        return false;

    take_from_bios();
    wr(rd(op + OP_USBCMD) & ~CMD_RUN, op + OP_USBCMD);     /* Stop, then reset */
    if (!wait_until(op + OP_USBSTS, STS_HALTED, STS_HALTED))
        return false;
    wr(CMD_RESET, op + OP_USBCMD);
    if (!wait_until(op + OP_USBCMD, CMD_RESET, 0) || !wait_until(op + OP_USBSTS, STS_NOT_READY, 0))
        return false;

    /* Tables in memory: device contexts, scratchpad pages (the controller's own working
     * memory, if it asks for any), command ring, event ring and its segment table. */
    dcbaa = new_page();
    uint64_t *erst = new_page();
    events = new_page();
    dma = new_page();
    if (!dcbaa || !erst || !events || !dma || !ring_init(&command_ring))
        return false;
    report = dma + PAGE_SIZE - REPORT_SIZE;
    uint32_t scratchpads = (params2 >> 27) | ((params2 >> 21) & 0x1F) << 5;
    if (scratchpads) {
        uint64_t *array = new_page();
        if (!array || scratchpads > PAGE_SIZE / 8)
            return false;
        for (uint32_t i = 0; i < scratchpads; i++)
            if (!(array[i] = (uint64_t)new_page()))
                return false;
        dcbaa[0] = (uint64_t)array;
    }
    erst[0] = (uint64_t)events;                 /* One segment: address, size in TRBs */
    erst[1] = RING_TRBS;
    event_index = 0;
    event_cycle = 1;

    wr(slots, op + OP_CONFIG);
    wr64((uint64_t)dcbaa, op + OP_DCBAAP);
    wr64((uint64_t)command_ring.trbs | TRB_CYCLE, op + OP_CRCR);
    wr(1, runtime + RT_ERSTSZ);
    wr64((uint64_t)events, runtime + RT_ERDP);
    wr64((uint64_t)erst, runtime + RT_ERSTBA);
    wr(CMD_RUN, op + OP_USBCMD);
    return wait_until(op + OP_USBSTS, STS_HALTED, 0);
}

/* ---- Device ---- */

/* Resets the port if needed (USB 2 ports; USB 3 ports enable themselves); returns its speed. */
static uint32_t port_enable(uint32_t port)
{
    uint64_t portsc = op + OP_PORTSC(port);
    if (!(rd(portsc) & PORT_CONNECTED))
        return 0;
    if (!(rd(portsc) & PORT_ENABLED)) {
        wr(PORT_POWER | PORT_RESET, portsc);    /* 0 to the "changed" bits: they stay */
        if (!wait_until(portsc, PORT_RESET_CHANGE, PORT_RESET_CHANGE))
            return 0;
        wr(PORT_POWER | PORT_CHANGE_BITS, portsc);
        if (!(rd(portsc) & PORT_ENABLED))
            return 0;
    }
    return (rd(portsc) >> PORT_SPEED_SHIFT) & PORT_SPEED_MASK;
}

/* Looks through the configuration descriptor (in dma) for a boot keyboard interface and
 * its interrupt IN endpoint. Returns the endpoint descriptor, interface number in *iface. */
static const uint8_t *find_keyboard(uint32_t length, uint32_t *iface)
{
    bool keyboard = false;
    for (uint32_t at = 0; at + 1 < length && dma[at] > 0; at += dma[at]) {
        const uint8_t *d = dma + at;            /* d[0] = length, d[1] = type */
        if (d[1] == DESC_INTERFACE) {
            keyboard = d[5] == HID_CLASS && d[6] == HID_BOOT_SUBCLASS && d[7] == HID_KEYBOARD;
            *iface = d[2];
        } else if (d[1] == DESC_ENDPOINT && keyboard && (d[2] & EP_DIR_IN) &&
                   (d[3] & EP_ATTR_MASK) == EP_ATTR_INTERRUPT) {
            return d;
        }
    }
    return NULL;
}

static bool device_init(uint32_t port, uint32_t speed)
{
    uint32_t slot = command(0, TRB_TYPE(TRB_ENABLE_SLOT));
    void *input = new_page(), *output = new_page();
    if (!slot || !input || !output || !ring_init(&ep0_ring))
        return false;
    dcbaa[slot] = (uint64_t)output;

    /* Address Device: the slot context (speed, port) and endpoint 0 */
    uint32_t max_packet = speed == SPEED_HIGH ? MAX_PACKET_HIGH :
                          speed == SPEED_FULL || speed == SPEED_LOW ? MAX_PACKET_LOW_FULL :
                          MAX_PACKET_SUPER;
    context(input, 0)[1] = 1u << 0 | 1u << EP0_ID;           /* "Add" flags: slot + ep 0 */
    context(input, 1)[0] = speed << SLOT_SPEED_SHIFT | (uint32_t)EP0_ID << SLOT_ENTRIES_SHIFT;
    context(input, 1)[1] = (port + 1) << SLOT_PORT_SHIFT;    /* Ports count from 1 here */
    uint32_t *ep0 = context(input, 1 + EP0_ID);
    ep0[1] = EP_ERRORS | EP_TYPE_CONTROL << EP_TYPE_SHIFT | max_packet << EP_MAX_PACKET_SHIFT;
    *(uint64_t *)&ep0[2] = (uint64_t)ep0_ring.trbs | EP_DEQUEUE_CYCLE;
    ep0[4] = 8;                                 /* Average TRB length (a setup packet) */
    barrier();
    if (!command((uint64_t)input, TRB_TYPE(TRB_ADDRESS_DEVICE) | TRB_SLOT(slot)))
        return false;

    /* The configuration descriptor: its first 9 bytes give the total length */
    if (!control(slot, TYPE_IN_STANDARD, REQ_GET_DESCRIPTOR, DESC_CONFIG << 8, 0,
                 CONFIG_HEADER_SIZE))
        return false;
    uint32_t total = dma[2] | dma[3] << 8, config = dma[5], iface = 0;
    if (total > PAGE_SIZE - REPORT_SIZE)
        return false;
    if (!control(slot, TYPE_IN_STANDARD, REQ_GET_DESCRIPTOR, DESC_CONFIG << 8, 0, total))
        return false;
    const uint8_t *ep = find_keyboard(total, &iface);
    if (!ep)
        return false;
    uint32_t number = ep[2] & EP_NUMBER_MASK, ep_packet = ep[4] | ep[5] << 8, frames = ep[6];
    if (!control(slot, TYPE_OUT_STANDARD, REQ_SET_CONFIG, config, 0, 0) ||
        !control(slot, TYPE_OUT_INTERFACE, REQ_SET_PROTOCOL, HID_BOOT_PROTOCOL, iface, 0))
        return false;

    /* Configure Endpoint: the interrupt IN endpoint gets its own ring. Its polling interval
     * is 2^n x 125 us: from milliseconds (low/full speed) or already 2^(n-1) (high speed+). */
    if (!ring_init(&key_ring))
        return false;
    uint32_t id = 2 * number + 1, interval = INTERVAL_FRAMES_SHIFT;
    if (speed == SPEED_FULL || speed == SPEED_LOW)
        for (uint32_t f = frames; f > 1; f >>= 1)
            interval++;
    else
        interval = frames - 1;
    memset(input, 0, PAGE_SIZE);
    context(input, 0)[1] = 1u << 0 | 1u << id;
    context(input, 1)[0] = speed << SLOT_SPEED_SHIFT | id << SLOT_ENTRIES_SHIFT;
    context(input, 1)[1] = (port + 1) << SLOT_PORT_SHIFT;
    uint32_t *epc = context(input, 1 + id);
    epc[0] = interval << EP_INTERVAL_SHIFT;
    epc[1] = EP_ERRORS | EP_TYPE_INTERRUPT_IN << EP_TYPE_SHIFT | ep_packet << EP_MAX_PACKET_SHIFT;
    *(uint64_t *)&epc[2] = (uint64_t)key_ring.trbs | EP_DEQUEUE_CYCLE;
    epc[4] = REPORT_SIZE;
    barrier();
    if (!command((uint64_t)input, TRB_TYPE(TRB_CONFIGURE_EP) | TRB_SLOT(slot)))
        return false;
    key_slot = slot;
    key_endpoint = id;
    return true;
}

void usb_init(void)
{
    base = find_controller();
    if (!base) {
        kprintf("USB: no xHCI controller\n");
        return;
    }
    uint32_t ports;
    if (!map_registers(base, base + PAGE_SIZE) || !controller_init(&ports)) {
        kprintf("USB: the xHCI controller at 0x%lx does not start\n", base);
        return;
    }
    for (uint32_t port = 0; port < ports; port++) {
        uint32_t speed = port_enable(port);
        if (speed && device_init(port, speed)) {
            kprintf("USB: keyboard on port %u\n", port + 1);
            request_report();
            return;
        }
    }
    kprintf("USB: no keyboard found\n");
}

/* ---- Key reports ---- */

static void key_down(uint8_t usage, uint8_t modifiers)
{
    if (usage == USAGE_CAPS_LOCK) {
        caps_lock = !caps_lock;
        return;
    }
    if (usage >= sizeof(usage_to_key) || !usage_to_key[usage])
        return;
    int mods = (modifiers & MOD_BITS_SHIFT ? MOD_SHIFT : 0) |
               (modifiers & MOD_BITS_CTRL ? MOD_CTRL : 0) |
               (modifiers & MOD_BITS_ALTGR ? MOD_ALTGR : 0) | (caps_lock ? MOD_CAPS : 0);
    uint32_t c = keymap_char(usage_to_key[usage], mods);
    if (c)
        kernel_key_pressed(c);
}

static bool held(const uint8_t *r, uint8_t usage)
{
    for (int i = REPORT_FIRST_KEY; i < REPORT_SIZE; i++)
        if (r[i] == usage)
            return true;
    return false;
}

static void key_event(uint8_t usage, bool pressed)
{
    if (usage < sizeof(usage_to_key) && usage_to_key[usage])
        kernel_key_event(usage_to_key[usage], pressed);
}

/* Takes the report the controller just wrote. A key press may not return here: Ctrl+C stops
 * the running program and switches to another task. So everything else is done first: the
 * report is copied, the next one requested, and "previous" updated; the keys go last. */
static void handle_report(bool ok)
{
    uint8_t now[REPORT_SIZE], before[REPORT_SIZE];
    memcpy(now, report, REPORT_SIZE);
    request_report();
    if (!ok || now[REPORT_FIRST_KEY] == USAGE_ROLLOVER)
        return;
    memcpy(before, previous, REPORT_SIZE);
    memcpy(previous, now, REPORT_SIZE);
    /* A report lists the keys held now: comparing it with the previous one gives the presses
     * and releases (games need both). */
    for (int bit = 0; bit < 8; bit++)
        if ((now[0] ^ before[0]) >> bit & 1 && modifier_key[bit])
            kernel_key_event(modifier_key[bit], now[0] >> bit & 1);
    for (int i = REPORT_FIRST_KEY; i < REPORT_SIZE; i++) {
        if (before[i] && !held(now, before[i]))
            key_event(before[i], false);
        if (now[i] && !held(before, now[i]))
            key_event(now[i], true);
    }
    for (int i = REPORT_FIRST_KEY; i < REPORT_SIZE; i++)
        if (now[i] && !held(before, now[i]))
            key_down(now[i], now[0]);
}

void usb_poll(void)
{
    if (!key_slot)
        return;
    struct trb e;
    while (next_event(&e))
        if (TRB_TYPE_OF(e.control) == TRB_TRANSFER_EVENT && e.control >> 24 == key_slot)
            handle_report(completion_code(&e) == CODE_SUCCESS ||
                          completion_code(&e) == CODE_SHORT_PACKET);
}
