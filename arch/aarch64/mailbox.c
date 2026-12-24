/*
 * mailbox.c — Talking to the Pi's GPU firmware through the "property mailbox".
 *
 * On the Pi the GPU (VideoCore) owns much of the hardware: it allocates the framebuffer, knows
 * the memory size and sets the clocks. The ARM core asks it with a message in memory: a list
 * of "tags" (request id, buffer size, values). The message's address is written to the
 * mailbox register; the firmware writes its answers into the same buffer and replies through
 * the mailbox. The firmware reads RAM directly, not through the ARM's data cache, so the
 * buffer is cleaned to RAM before and invalidated after the call (dc civac).
 * Sources: Raspberry Pi firmware wiki "Mailbox property interface"; BCM2711 datasheet 1.2
 * (bus addresses).
 */
#include <stddef.h>

#include "arch.h"
#include "aarch64.h"

#define MBOX_BASE       (PERIPHERAL_BASE + 0xB880)
#define MBOX_READ       (MBOX_BASE + 0x00)      /* Mailbox 0: messages from the GPU */
#define MBOX_STATUS     (MBOX_BASE + 0x18)
#define MBOX_WRITE      (MBOX_BASE + 0x20)      /* Mailbox 1: messages to the GPU */
#define MBOX_FULL       0x80000000
#define MBOX_EMPTY      0x40000000
#define CHANNEL_PROPERTY 8                      /* Property tags, ARM -> VideoCore */
#define CHANNEL_MASK    0xF

#define CODE_REQUEST    0
#define CODE_SUCCESS    0x80000000
#define TAG_END         0

#define TAG_GET_ARM_MEMORY      0x00010005
#define TAG_GET_CLOCK_RATE      0x00030002
#define TAG_NOTIFY_XHCI_RESET   0x00030058
#define TAG_ALLOCATE_BUFFER     0x00040001
#define TAG_GET_PITCH           0x00040008
#define TAG_SET_PHYSICAL_SIZE   0x00048003
#define TAG_SET_VIRTUAL_SIZE    0x00048004
#define TAG_SET_DEPTH           0x00048005
#define TAG_SET_PIXEL_ORDER     0x00048006

#define SCREEN_WIDTH    1024            /* Same mode as the PC (VBE) */
#define SCREEN_HEIGHT   768
#define SCREEN_BPP      32
#define PIXEL_ORDER_RGB 1
#define FB_ALIGN        4096
/* The GPU hands out bus addresses; the top two bits only select its cache alias. */
#define BUS_TO_PHYS     0x3FFFFFFF

/* The buffer must be 16-byte aligned: the low 4 bits of the address carry the channel. */
static volatile uint32_t message[36] __attribute__((aligned(16)));

/* "Clean and invalidate": writes cached data to RAM and drops it from the cache, so both
 * the firmware and we see RAM. Harmless while the MMU (and so the cache) is still off. */
static void sync_message(void)
{
    uint64_t line = dcache_line();
    for (uint64_t a = (uint64_t)message & ~(line - 1); a < (uint64_t)message + sizeof(message); a += line)
        __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");     /* Wait until it is done */
}

/* Sends message[] (filled in by the caller) and waits for the answer; false on failure. */
static bool mailbox_call(void)
{
    uint32_t value = (uint32_t)(uint64_t)message | CHANNEL_PROPERTY;
    sync_message();
    while (mmio_read(MBOX_STATUS) & MBOX_FULL)
        ;
    mmio_write(MBOX_WRITE, value);
    for (;;) {
        while (mmio_read(MBOX_STATUS) & MBOX_EMPTY)
            ;
        if (mmio_read(MBOX_READ) == value)      /* Our answer (not one for another channel) */
            break;
    }
    sync_message();
    return message[1] == CODE_SUCCESS;
}

/* Appends a tag with n value words (the first ones from values, the rest 0) at position *at;
 * returns the index of its first value word, where the answer will be. */
static int add_tag(int *at, uint32_t id, int n, const uint32_t *values, int given)
{
    int i = *at;
    message[i] = id;
    message[i + 1] = n * 4;                     /* Value buffer size in bytes */
    message[i + 2] = CODE_REQUEST;
    for (int k = 0; k < n; k++)
        message[i + 3 + k] = k < given ? values[k] : 0;
    *at = i + 3 + n;
    return i + 3;
}

static void finish(int at)
{
    message[at] = TAG_END;
    message[0] = (at + 1) * 4;                  /* Total size in bytes */
    message[1] = CODE_REQUEST;
}

/* Fills in boot_info's memory map and framebuffer (the job of Stage 2 on the PC). */
void mailbox_boot_info(struct boot_info *bi, struct mem_region *region)
{
    const uint32_t size[] = { SCREEN_WIDTH, SCREEN_HEIGHT };
    const uint32_t depth[] = { SCREEN_BPP }, order[] = { PIXEL_ORDER_RGB }, align[] = { FB_ALIGN };
    int at = 2;
    int mem = add_tag(&at, TAG_GET_ARM_MEMORY, 2, NULL, 0);
    add_tag(&at, TAG_SET_PHYSICAL_SIZE, 2, size, 2);
    int virt = add_tag(&at, TAG_SET_VIRTUAL_SIZE, 2, size, 2);
    int bpp = add_tag(&at, TAG_SET_DEPTH, 1, depth, 1);
    int pixo = add_tag(&at, TAG_SET_PIXEL_ORDER, 1, order, 1);
    int buf = add_tag(&at, TAG_ALLOCATE_BUFFER, 2, align, 1);
    int pitch = add_tag(&at, TAG_GET_PITCH, 1, NULL, 0);
    finish(at);
    if (!mailbox_call())
        return;                                 /* No memory map: kernel_main will panic */

    /* The ARM's share of RAM, starting at 0 (the GPU keeps the top part of the first GiB). */
    *region = (struct mem_region){ .base = message[mem], .length = message[mem + 1],
                                   .type = MEM_USABLE, .acpi_attr = 1 };
    bi->mem_region_count = 1;

    if (message[buf] == 0 || message[bpp] != SCREEN_BPP)
        return;                                 /* No screen: serial port only */
    bool rgb = message[pixo] == PIXEL_ORDER_RGB;
    bi->fb = (struct framebuffer_info){
        .base = message[buf] & BUS_TO_PHYS, .size = message[buf + 1],
        .width = message[virt], .height = message[virt + 1], .pitch = message[pitch],
        .bpp = SCREEN_BPP,
        /* RGB order: red in the lowest byte of a pixel; BGR: blue there (as on the PC) */
        .red_shift = rgb ? 0 : 16, .red_size = 8, .green_shift = 8, .green_size = 8,
        .blue_shift = rgb ? 16 : 0, .blue_size = 8,
    };
}


/* Rate of one of the clocks the GPU controls, in Hz (0 if unknown). */
uint32_t mailbox_clock_rate(uint32_t clock_id)
{
    const uint32_t id[] = { clock_id };
    int at = 2;
    int rate = add_tag(&at, TAG_GET_CLOCK_RATE, 2, id, 1);
    finish(at);
    return mailbox_call() ? message[rate + 1] : 0;
}

/* After a reset, the VL805 USB chip has no program of its own to run: the firmware loads it
 * (from the Pi's boot EEPROM). pci_address: the chip's bus << 20 | slot << 15 | function << 12.
 * Source: Linux drivers/firmware/raspberrypi.c, rpi_firmware_init_vl805. */
bool mailbox_notify_xhci_reset(uint32_t pci_address)
{
    const uint32_t address[] = { pci_address };
    int at = 2;
    add_tag(&at, TAG_NOTIFY_XHCI_RESET, 1, address, 1);
    finish(at);
    return mailbox_call();
}
