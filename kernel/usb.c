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
 * Steps: find the controller (arch_xhci_base: on PCI) -> reset it -> give it its rings and
 * tables -> for each port with a device: reset the port, "Enable Slot" (the controller's
 * record of the device), "Address Device" (gives the device its address) -> read the
 * configuration descriptor to find a boot keyboard and its interrupt endpoint -> choose the
 * configuration, ask for the simple "boot protocol" report -> "Configure Endpoint" -> queue a
 * report request. A hub on a port is set up too and its own ports searched the same way: the
 * Pi 4's USB sockets are all behind a hub chip on the board (USB 2.0 chapter 11).
 * Boot keyboard report, 8 bytes: modifier bits, 0, then up to 6 keys held down (HID usage
 * codes). A key is new when it was not in the previous report; it is converted to a key
 * number and goes through the same Turkish Q layout as the PS/2 keyboard (keymap.c).
 *
 * Simplifications: only the first keyboard is used; no interrupts, the event ring is polled
 * on every timer tick (100 Hz: at most 10 ms delay); only one hub level (a hub
 * behind a hub is not searched). Memory from the PMM is identity mapped, so its virtual
 * address is also the physical address the controller needs; the controller reads and writes
 * it directly (DMA), so it is mapped MAP_DMA and arch_dma_barrier orders our accesses.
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
#include "task.h"
#include "usb.h"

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
#define TRB_EVALUATE_CONTEXT 13
#define TRB_TRANSFER_EVENT  32
#define TRB_COMMAND_DONE    33
#define CODE_SUCCESS        1           /* Completion codes (event status bits 24-31) */
#define CODE_SHORT_PACKET   13
#define RING_TRBS           (PAGE_SIZE / 16)   /* One page per ring, the last TRB is the link */

/* ---- Contexts: the controller's record of a device (slot) and its endpoints ---- */
#define SLOT_SPEED_SHIFT    20
#define SLOT_ENTRIES_SHIFT  27          /* Number of the last valid endpoint context */
#define SLOT_PORT_SHIFT     16
#define SLOT_HUB            (1u << 26)  /* Dword 0: the device is a hub */
#define SLOT_HUB_PORTS_SHIFT 24         /* Dword 1: its number of ports */
#define SLOT_TT_PORT_SHIFT  8           /* Dword 2: TT hub slot (bits 0-7), TT port (8-15), */
#define SLOT_TT_TIME_SHIFT  16          /* the hub's TT think time (16-17) */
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
#define REQ_GET_STATUS      0
#define REQ_CLEAR_FEATURE   1
#define REQ_SET_FEATURE     3
#define REQ_GET_DESCRIPTOR  6
#define REQ_SET_CONFIG      9
#define REQ_SET_PROTOCOL    0x0B
#define TYPE_IN_STANDARD    0x80        /* bmRequestType: device to host, standard, device */
#define TYPE_OUT_STANDARD   0x00
#define TYPE_OUT_INTERFACE  0x21        /* host to device, class request, interface */
#define TYPE_IN_HUB         0xA0        /* device to host, class request, device (the hub) */
#define TYPE_IN_PORT        0xA3        /* device to host, class request, "other" (a hub port) */
#define TYPE_OUT_PORT       0x23
#define DESC_DEVICE         1
#define DESC_CONFIG         2
#define DESC_INTERFACE      4
#define DESC_ENDPOINT       5
#define CONFIG_HEADER_SIZE  9
#define DEVICE_HEADER_SIZE  8           /* Device descriptor up to bMaxPacketSize0 (byte 7) */
#define DEVICE_MAX_PACKET   7
#define HID_CLASS           3
#define HID_BOOT_SUBCLASS   1
#define HID_KEYBOARD        1
#define HID_BOOT_PROTOCOL   0
#define EP_DIR_IN           0x80        /* Endpoint address bit 7 */
#define EP_NUMBER_MASK      0x0F
#define EP_ATTR_INTERRUPT   3
#define EP_ATTR_MASK        3

/* ---- Hubs (USB 2.0 chapter 11.24) ---- */
#define HUB_CLASS           9
#define DESC_HUB            0x29
#define HUB_DESC_SIZE       9           /* Ports in byte 2, characteristics 3-4, power time 5 */
#define HUB_TT_TIME_SHIFT   5           /* wHubCharacteristics bits 5-6: TT think time */
#define HUB_TT_TIME_MASK    3
#define HUB_POWER_UNIT_MS   2           /* bPwrOn2PwrGood counts 2 ms units */
#define FEATURE_PORT_RESET  4
#define FEATURE_PORT_POWER  8
#define FEATURE_C_PORT_RESET 20
#define HUB_STATUS_SIZE     4           /* Port status (bits 0-15) + its change bits (16-31) */
#define HUB_PORT_CONNECTED  (1u << 0)
#define HUB_PORT_LOW_SPEED  (1u << 9)
#define HUB_PORT_HIGH_SPEED (1u << 10)
#define HUB_PORT_RESET_DONE (1u << 20)  /* C_PORT_RESET */
#define MAX_HUB_PORTS       15          /* A route string level holds a 4-bit port number */

/* ---- Waits (USB 2.0 7.1.7.3, 7.1.7.5) ---- */
#define CONNECT_MS          200         /* After power-on, until a device shows up as connected */
#define DEBOUNCE_MS         100         /* A new connection settles (TATTDB) */
#define RESET_RECOVERY_MS   20          /* After a port reset: TRSTRCY = 10 ms, + 1 timer tick, as */
                                        /* task_sleep may wake up to one tick early */
#define RESET_POLL_MS       10
#define RESET_POLLS         50

/* ---- Boot keyboard report ---- */
#define REPORT_SIZE         8
#define REPORT_FIRST_KEY    2
#define USAGE_ROLLOVER      0x01        /* "Too many keys held": the report has no keys */
#define USAGE_CAPS_LOCK     0x39
#define MOD_BITS_CTRL       0x11        /* Left Ctrl (bit 0), right Ctrl (bit 4) */
#define MOD_BITS_SHIFT      0x22        /* Left Shift (bit 1), right Shift (bit 5) */
#define MOD_BITS_ALTGR      0x40        /* Right Alt (bit 6) */

/* Key repeat. A PS/2 keyboard repeats a held key by itself, a USB one leaves it to us. */
#define REPEAT_DELAY_MS     500
#define REPEAT_PERIOD_MS    40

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

/* A USB device as the controller knows it. route: the hub port it is on, 0 = directly on a
 * root port (the "route string" has a 4-bit port number per hub level; we follow one level).
 * A low or full speed device behind a high speed hub talks through the hub's "transaction
 * translator" (TT), which turns the hub's fast transfers into slow ones: tt_slot is then the
 * hub's slot, 0 otherwise. */
struct device {
    uint32_t slot, speed, root_port, route, tt_slot;
    struct ring ep0;                            /* Its control endpoint's transfer ring */
    void *input;                                /* Its input context (see device_address) */
};

/* HID usage (keyboard page) -> key number of keymap.c. 0 = not used. */
static const uint8_t usage_to_key[] = {
    [0x04] = 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, /* a-l */
    0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, /* m-z */
    [0x1E] = 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,     /* 1 ... 0 */
    [0x28] = 0x1C, 0x01, 0x0E, 0x0F, 0x39,          /* Enter, Esc, Backspace, Tab, Space */
    [0x2D] = 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B,    /* - = [ ] \ and the non-US # key */
    [0x33] = 0x27, 0x28, 0x29, 0x33, 0x34, 0x35,    /* ; ' ` , . / */
    [0x4A] = 0x47, 0x49, 0x53, 0x4F, 0x51,          /* Home, Page Up, Delete, End, Page Down */
    [0x4F] = 0x4D, 0x4B, 0x50, 0x48,                /* Arrows right, left, down, up = keypad 6 4 2 8 */
    [0x55] = 0x37, [0x58] = 0x1C, [0x64] = 0x56,    /* Keypad *, keypad Enter, the < > key */
};

/* Bits of the report's modifier byte -> key numbers: left Ctrl, Shift, Alt, GUI, then the
 * right ones. 0 = not passed on. */
static const uint8_t modifier_key[8] = { 0x1D, 0x2A, 0x38, 0, 0x1D, 0x36, 0x38, 0 };

static uint64_t base, op, runtime, doorbells;   /* Register blocks (identity mapped) */
static uint32_t context_size;                   /* 32 or 64 bytes */
static uint64_t *dcbaa;                         /* Device context base address array */
static struct ring command_ring, key_ring;
static volatile struct trb *events;             /* The event ring (one page) */
static uint32_t event_index, event_cycle;
static uint8_t *dma;                            /* A page for descriptors and reports */
static uint8_t *report;                         /* Where the controller writes key reports */
static uint8_t previous[REPORT_SIZE];
static uint32_t key_slot, key_endpoint;         /* 0 = no keyboard */
static bool caps_lock;
static uint8_t repeat_key;                      /* Usage code of the last key pressed, 0 = released */
static uint64_t repeat_at;                      /* When (uptime) it is typed again */

static uint32_t rd(uint64_t addr) { return *(volatile uint32_t *)addr; }
static void wr(uint32_t value, uint64_t addr) { *(volatile uint32_t *)addr = value; }

/* 64-bit registers are written as two halves, low first. */
static void wr64(uint64_t value, uint64_t addr)
{
    wr((uint32_t)value, addr);
    wr((uint32_t)(value >> 32), addr + 4);
}

/* A zeroed page the controller can use; 0 if memory is full. */
static void *new_page(void)
{
    uint64_t page = pmm_alloc();
    if (page && !arch_map(0, page, page, MAP_WRITE | MAP_DMA))
        return 0;
    return (void *)page;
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
    arch_dma_barrier();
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
    arch_dma_barrier();                         /* The rest of the TRB only after its cycle bit */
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
    arch_dma_barrier();
    wr(0, doorbells);                           /* Doorbell 0: the command ring */
    struct trb e;
    if (!wait_event(TRB_COMMAND_DONE, &e) || completion_code(&e) != CODE_SUCCESS)
        return 0;
    return e.control >> 24;
}

/* A control transfer on endpoint 0 (USB 2.0 9.3): setup packet, optional IN data into dma,
 * status. */
static bool control(struct device *d, uint8_t type, uint8_t request, uint16_t value,
                    uint16_t index, uint16_t length)
{
    uint64_t setup = type | (uint64_t)request << 8 | (uint64_t)value << 16 |
                     (uint64_t)index << 32 | (uint64_t)length << 48;
    ring_push(&d->ep0, setup, 8, TRB_TYPE(TRB_SETUP) | TRB_IMMEDIATE |
                                 (length ? TRB_TRANSFER_IN : 0));
    if (length)
        ring_push(&d->ep0, (uint64_t)dma, length, TRB_TYPE(TRB_DATA) | TRB_IN);
    /* The status stage goes the other way than the data (IN when there is no data). */
    ring_push(&d->ep0, 0, 0, TRB_TYPE(TRB_STATUS) | TRB_IOC | (length ? 0 : TRB_IN));
    arch_dma_barrier();
    wr(EP0_ID, doorbells + 4 * d->slot);
    struct trb e;
    return wait_event(TRB_TRANSFER_EVENT, &e) &&
           (completion_code(&e) == CODE_SUCCESS || completion_code(&e) == CODE_SHORT_PACKET);
}

/* Context i of an input context: 0 = input control, 1 = slot, 1 + id = endpoint id. */
static uint32_t *context(void *input, uint32_t i)
{
    return (uint32_t *)((uint8_t *)input + i * context_size);
}

/* The slot context: where the device is and how fast; entries = its last endpoint id. */
static uint32_t *set_slot_context(const struct device *d, uint32_t entries)
{
    uint32_t *slot = context(d->input, 1);
    slot[0] = d->route | d->speed << SLOT_SPEED_SHIFT | entries << SLOT_ENTRIES_SHIFT;
    slot[1] = d->root_port << SLOT_PORT_SHIFT;
    slot[2] = d->tt_slot ? d->tt_slot | d->route << SLOT_TT_PORT_SHIFT : 0;
    return slot;
}

/* Asks the keyboard for one report (8 bytes into "report"). */
static void request_report(void)
{
    ring_push(&key_ring, (uint64_t)report, REPORT_SIZE, TRB_TYPE(TRB_NORMAL) | TRB_IOC);
    arch_dma_barrier();
    wr(key_endpoint, doorbells + 4 * key_slot);
}

/* ---- Controller ---- */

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
        task_sleep(RESET_RECOVERY_MS);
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

/* Gives the device a slot and an address; its control endpoint (ep0) is then ready. */
static bool device_address(struct device *d)
{
    d->slot = command(0, TRB_TYPE(TRB_ENABLE_SLOT));
    void *output = new_page();
    d->input = new_page();
    if (!d->slot || !output || !d->input || !ring_init(&d->ep0))
        return false;
    dcbaa[d->slot] = (uint64_t)output;

    /* Address Device: the slot context (speed, port) and endpoint 0 */
    uint32_t max_packet = d->speed == SPEED_HIGH ? MAX_PACKET_HIGH :
                          d->speed == SPEED_FULL || d->speed == SPEED_LOW ? MAX_PACKET_LOW_FULL :
                          MAX_PACKET_SUPER;
    context(d->input, 0)[1] = 1u << 0 | 1u << EP0_ID;        /* "Add" flags: slot + ep 0 */
    set_slot_context(d, EP0_ID);
    uint32_t *ep0 = context(d->input, 1 + EP0_ID);
    ep0[1] = EP_ERRORS | EP_TYPE_CONTROL << EP_TYPE_SHIFT | max_packet << EP_MAX_PACKET_SHIFT;
    *(uint64_t *)&ep0[2] = (uint64_t)d->ep0.trbs | EP_DEQUEUE_CYCLE;
    ep0[4] = 8;                                 /* Average TRB length (a setup packet) */
    arch_dma_barrier();
    if (!command((uint64_t)d->input, TRB_TYPE(TRB_ADDRESS_DEVICE) | TRB_SLOT(d->slot)))
        return false;

    /* A full speed device's control packets may be 8, 16, 32 or 64 bytes: the first 8 bytes
     * of its device descriptor say which; if not 8, "Evaluate Context" tells the controller. */
    if (d->speed != SPEED_FULL)
        return true;
    if (!control(d, TYPE_IN_STANDARD, REQ_GET_DESCRIPTOR, DESC_DEVICE << 8, 0, DEVICE_HEADER_SIZE))
        return false;
    if (dma[DEVICE_MAX_PACKET] == MAX_PACKET_LOW_FULL)
        return true;
    context(d->input, 0)[1] = 1u << EP0_ID;
    ep0[1] = EP_ERRORS | EP_TYPE_CONTROL << EP_TYPE_SHIFT |
             (uint32_t)dma[DEVICE_MAX_PACKET] << EP_MAX_PACKET_SHIFT;
    arch_dma_barrier();
    return command((uint64_t)d->input, TRB_TYPE(TRB_EVALUATE_CONTEXT) | TRB_SLOT(d->slot)) != 0;
}

/* The keyboard's configuration descriptor is in dma: choose the boot protocol and give its
 * interrupt IN endpoint a ring of its own (Configure Endpoint). */
static bool keyboard_init(struct device *d, uint32_t config, uint32_t total)
{
    uint32_t iface = 0;
    const uint8_t *ep = find_keyboard(total, &iface);
    if (!ep)
        return false;
    uint32_t number = ep[2] & EP_NUMBER_MASK, ep_packet = ep[4] | ep[5] << 8, frames = ep[6];
    if (!control(d, TYPE_OUT_STANDARD, REQ_SET_CONFIG, config, 0, 0) ||
        !control(d, TYPE_OUT_INTERFACE, REQ_SET_PROTOCOL, HID_BOOT_PROTOCOL, iface, 0))
        return false;

    /* The polling interval is 2^n x 125 us: from milliseconds (low/full speed) or already
     * 2^(n-1) (high speed+). */
    if (!ring_init(&key_ring))
        return false;
    uint32_t id = 2 * number + 1, interval = INTERVAL_FRAMES_SHIFT;
    if (d->speed == SPEED_FULL || d->speed == SPEED_LOW)
        for (uint32_t f = frames; f > 1; f >>= 1)
            interval++;
    else
        interval = frames - 1;
    memset(d->input, 0, PAGE_SIZE);
    context(d->input, 0)[1] = 1u << 0 | 1u << id;
    set_slot_context(d, id);
    uint32_t *epc = context(d->input, 1 + id);
    epc[0] = interval << EP_INTERVAL_SHIFT;
    epc[1] = EP_ERRORS | EP_TYPE_INTERRUPT_IN << EP_TYPE_SHIFT | ep_packet << EP_MAX_PACKET_SHIFT;
    *(uint64_t *)&epc[2] = (uint64_t)key_ring.trbs | EP_DEQUEUE_CYCLE;
    epc[4] = REPORT_SIZE;
    arch_dma_barrier();
    if (!command((uint64_t)d->input, TRB_TYPE(TRB_CONFIGURE_EP) | TRB_SLOT(d->slot)))
        return false;
    kprintf("USB: keyboard on port %u", d->root_port);
    if (d->route)
        kprintf(".%u", d->route);
    kprintf("\n");
    key_endpoint = id;
    key_slot = d->slot;                         /* From now on usb_poll takes its reports */
    return true;
}

/* Port status and change bits of a hub port (0 if the hub does not answer). */
static uint32_t hub_port_status(struct device *hub, uint32_t port)
{
    if (!control(hub, TYPE_IN_PORT, REQ_GET_STATUS, 0, port, HUB_STATUS_SIZE))
        return 0;
    return dma[0] | dma[1] << 8 | dma[2] << 16 | (uint32_t)dma[3] << 24;
}

/* Resets a hub port with a device on it; returns the device's speed, 0 = none. */
static uint32_t hub_port_enable(struct device *hub, uint32_t port)
{
    if (!(hub_port_status(hub, port) & HUB_PORT_CONNECTED) ||
        !control(hub, TYPE_OUT_PORT, REQ_SET_FEATURE, FEATURE_PORT_RESET, port, 0))
        return 0;
    uint32_t status = 0;
    for (int i = 0; i < RESET_POLLS && !(status & HUB_PORT_RESET_DONE); i++) {
        task_sleep(RESET_POLL_MS);
        status = hub_port_status(hub, port);
    }
    if (!(status & HUB_PORT_RESET_DONE) ||
        !control(hub, TYPE_OUT_PORT, REQ_CLEAR_FEATURE, FEATURE_C_PORT_RESET, port, 0))
        return 0;
    task_sleep(RESET_RECOVERY_MS);
    return status & HUB_PORT_LOW_SPEED ? SPEED_LOW :
           status & HUB_PORT_HIGH_SPEED ? SPEED_HIGH : SPEED_FULL;
}

static bool device_init(struct device *d);

/* A hub: tell the controller it is one (it needs that to use the hub's transaction
 * translator), switch its ports on, and look for a keyboard on each. */
static bool hub_init(struct device *hub, uint32_t config)
{
    if (!control(hub, TYPE_OUT_STANDARD, REQ_SET_CONFIG, config, 0, 0) ||
        !control(hub, TYPE_IN_HUB, REQ_GET_DESCRIPTOR, DESC_HUB << 8, 0, HUB_DESC_SIZE))
        return false;
    uint32_t ports = dma[2], think_time = (dma[3] >> HUB_TT_TIME_SHIFT) & HUB_TT_TIME_MASK;
    uint32_t power_ms = dma[5] * HUB_POWER_UNIT_MS;
    if (ports > MAX_HUB_PORTS)
        ports = MAX_HUB_PORTS;

    memset(hub->input, 0, PAGE_SIZE);
    context(hub->input, 0)[1] = 1u << 0;        /* Only the slot context changes */
    uint32_t *slot = set_slot_context(hub, EP0_ID);
    slot[0] |= SLOT_HUB;
    slot[1] |= ports << SLOT_HUB_PORTS_SHIFT;
    slot[2] |= think_time << SLOT_TT_TIME_SHIFT;
    arch_dma_barrier();
    if (!command((uint64_t)hub->input, TRB_TYPE(TRB_CONFIGURE_EP) | TRB_SLOT(hub->slot)))
        return false;

    for (uint32_t port = 1; port <= ports; port++)
        control(hub, TYPE_OUT_PORT, REQ_SET_FEATURE, FEATURE_PORT_POWER, port, 0);
    task_sleep(power_ms + DEBOUNCE_MS);
    for (uint32_t port = 1; port <= ports; port++) {
        uint32_t speed = hub_port_enable(hub, port);
        struct device child = {
            .speed = speed, .root_port = hub->root_port, .route = port,
            .tt_slot = hub->speed == SPEED_HIGH && speed != SPEED_HIGH ? hub->slot : 0,
        };
        if (speed && device_init(&child))
            return true;
    }
    return false;
}

/* Sets up the device on a port; true if it is a keyboard, or a hub with one behind it. */
static bool device_init(struct device *d)
{
    if (!device_address(d))
        return false;
    /* The configuration descriptor: its first 9 bytes give the total length */
    if (!control(d, TYPE_IN_STANDARD, REQ_GET_DESCRIPTOR, DESC_CONFIG << 8, 0,
                 CONFIG_HEADER_SIZE))
        return false;
    uint32_t total = dma[2] | dma[3] << 8, config = dma[5];
    if (total > PAGE_SIZE - REPORT_SIZE ||
        !control(d, TYPE_IN_STANDARD, REQ_GET_DESCRIPTOR, DESC_CONFIG << 8, 0, total))
        return false;
    /* A hub has a single interface, of the hub class, right after the 9-byte header */
    const uint8_t *iface = dma + CONFIG_HEADER_SIZE;
    if (iface[1] == DESC_INTERFACE && iface[5] == HUB_CLASS)
        return d->route == 0 && hub_init(d, config);
    return keyboard_init(d, config, total);
}

void usb_init(void)
{
    base = arch_xhci_base();
    if (!base) {
        kprintf("USB: no xHCI controller\n");
        return;
    }
    uint32_t ports;
    if (!map_registers(base, base + PAGE_SIZE) || !controller_init(&ports)) {
        kprintf("USB: the xHCI controller at 0x%lx does not start\n", base);
        return;
    }
    task_sleep(CONNECT_MS);                     /* Devices need a moment to show up */
    for (uint32_t port = 0; port < ports; port++) {
        struct device d = { .speed = port_enable(port), .root_port = port + 1 };
        if (d.speed && device_init(&d)) {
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
        if (now[i] && !held(before, now[i])) {
            key_event(now[i], true);
            repeat_key = now[i];
            repeat_at = uptime_ms() + REPEAT_DELAY_MS;
        }
    }
    if (!held(now, repeat_key))
        repeat_key = 0;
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
    if (repeat_key && repeat_key != USAGE_CAPS_LOCK && uptime_ms() >= repeat_at) {
        repeat_at = uptime_ms() + REPEAT_PERIOD_MS;
        key_down(repeat_key, previous[0]);      /* Last: like above, it may not return (Ctrl+C) */
    }
}
