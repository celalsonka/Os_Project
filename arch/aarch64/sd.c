/*
 * sd.c — SD card driver: reading and writing 512-byte sectors through an SDHCI controller.
 *
 * The x86 counterpart is ata.c. An SD card is not a register-level device like an IDE disk:
 * it is a small computer that understands numbered commands (CMD0 reset, CMD17 read a block,
 * CMD24 write a block, ...). The SD Host Controller (SDHCI, a standard register layout) sends a
 * command when we write its index to the command register, and moves the 512 data bytes
 * through its DATA register, 4 bytes at a time (no DMA: like ATA PIO).
 * Start-up (the SD "initialisation" sequence): reset the controller, give the card power and a
 * slow 400 kHz clock, CMD0 (go idle), CMD8 (voltage check), ACMD41 until the card is ready
 * (it also says whether it is "high capacity": addressed in blocks rather than bytes), CMD2 +
 * CMD3 (the card gets an address, RCA), CMD7 (select it); then a faster clock (TRANSFER_HZ).
 * Disks: the whole card is disk 0 (the "system" FAT volume starts at FS_LBA, partition 1,
 * where the Pi firmware also finds kernel8.img); disk 1 starts at partition 2 (the "user"
 * volume), whose position is read from the partition table (MBR) in sector 0.
 * Which controller: on a real Pi 4 the card slot is wired to EMMC2; QEMU's raspi4b attaches
 * the card to the older EMMC controller instead. Both are tried, EMMC2 first.
 * Sources: SD Physical Layer Simplified Specification v9 (chapter 4: commands, initialisation);
 * SD Host Controller Simplified Specification v4 (chapter 2: registers, 3: sequences);
 * BCM2711 ARM Peripherals datasheet (EMMC2 at 0x7E340000, EMMC at 0x7E300000).
 */
#include "arch.h"
#include "aarch64.h"
#include "kprintf.h"

#define EMMC2_BASE      (PERIPHERAL_BASE + 0x340000)
#define EMMC_BASE       (PERIPHERAL_BASE + 0x300000)

/* SDHCI registers (offsets). Only 32-bit accesses are used: the BCM2835 EMMC accepts no
 * others, so e.g. the transfer mode and the command are written together. */
#define REG_BLOCK       0x04    /* Block size (bits 11:0) and block count (31:16) */
#define REG_ARG         0x08
#define REG_COMMAND     0x0C    /* Transfer mode (15:0) and command (31:16) */
#define REG_RESPONSE    0x10
#define REG_DATA        0x20
#define REG_STATE       0x24    /* Present state */
#define REG_HOST        0x28    /* Host control (7:0), power control (15:8) */
#define REG_CONTROL     0x2C    /* Clock control (15:0), timeout (19:16), software reset (26:24) */
#define REG_INTERRUPT   0x30    /* Status (15:0) and error status (31:16); write 1 to clear */
#define REG_INT_ENABLE  0x34    /* Which events are recorded in REG_INTERRUPT */
#define REG_CAPS        0x40

#define STATE_CMD_INHIBIT  (1 << 0)
#define STATE_DATA_INHIBIT (1 << 1)
#define POWER_ON_3V3       (0xF << 8)   /* Bus power (bit 8) + 3.3 V (bits 11:9 = 111) */
#define CLOCK_INTERNAL_ON  (1 << 0)
#define CLOCK_STABLE       (1 << 1)
#define CLOCK_CARD_ON      (1 << 2)
#define CLOCK_DIV_MASK     0xFFC0       /* 10-bit divider: bits 15:8 = low 8, bits 7:6 = high 2 */
#define TIMEOUT_MAX        (0xE << 16)
#define RESET_ALL          (1 << 24)
#define RESET_LINES        (3 << 25)    /* Command and data line reset */
#define CAPS_BASE_CLOCK(c) (((c) >> 8) & 0xFF)  /* MHz; 0 = "ask the system" */

#define INT_CMD_DONE    (1 << 0)
#define INT_DATA_DONE   (1 << 1)
#define INT_WRITE_READY (1 << 4)
#define INT_READ_READY  (1 << 5)
#define INT_ERROR       (1 << 15)
#define INT_ALL         0xFFFFFFFF

/* Command register flags (upper half of REG_COMMAND) and transfer mode (lower half) */
#define RESP_NONE       0
#define RESP_136        1               /* R2 */
#define RESP_48         2               /* R1, R3, R6, R7 */
#define RESP_48_BUSY    3               /* R1b: the card may hold the line busy afterwards */
#define CMD_CRC_CHECK   (1 << 3)
#define CMD_INDEX_CHECK (1 << 4)
#define CMD_DATA        (1 << 5)
#define MODE_READ       (1 << 4)        /* Data direction: card -> host */

#define CMD_GO_IDLE         0
#define CMD_ALL_SEND_CID    2
#define CMD_SEND_RCA        3
#define CMD_SELECT          7
#define CMD_SEND_IF_COND    8
#define CMD_SEND_STATUS     13
#define CMD_READ_BLOCK      17
#define CMD_WRITE_BLOCK     24
#define CMD_APP             55          /* "The next command is an application command" */
#define ACMD_SEND_OP_COND   41

#define IF_COND_3V3     0x1AA           /* CMD8: voltage 2.7-3.6 V + check pattern 0xAA */
#define OCR_HCS         (1u << 30)      /* We support high capacity cards / card is one (CCS) */
#define OCR_READY       (1u << 31)
#define OCR_3V3         0x00FF8000      /* Voltage window 2.7-3.6 V */
#define STATUS_READY    (1 << 8)        /* R1: READY_FOR_DATA */

#define INIT_HZ         400000          /* The card's identification phase runs at <= 400 kHz */
/* The data clock. "Default speed" allows 25 MHz, but on a real Pi 4 (EMMC2) about 1 read in
 * 20 then failed with a data CRC error; at 12.5 MHz none in 600 (measured 2026-12-12). Half
 * the speed is still ~1.5 MB/s on the 1-bit bus, plenty for our files. Some errors remain
 * later on: see transfer_tries. */
#define TRANSFER_HZ     12500000
#define CLOCK_ID_EMMC2  12              /* Mailbox clock number of EMMC2 */
#define TIMEOUT         1000000
/* How long a data command may take. A card may keep the data line busy while it stores a
 * written block: up to 250 ms for SDHC, 500 ms for SDXC (SD Physical Layer Simplified
 * Specification, 4.6.2.2). The limit used to be a count of register reads (~0.2 s in QEMU)
 * and a write on the real Pi once timed out; with this one the error has not come back. */
#define WAIT_MS         1000
#define OP_COND_TRIES   1000
#define TRANSFER_TRIES  3
#define RETRY_WAIT_MS   10
#define WORDS           (SECTOR_SIZE / 4)
#define MBR_PART2_LBA   (0x1BE + 16 + 8)        /* Partition table entry 2, start sector */

static uint64_t base;                   /* The controller in use; 0 = no card */
static uint32_t rca;                    /* The card's relative address */
static bool block_addressed;            /* High capacity: addresses are block numbers */
static uint64_t user_lba;               /* Where partition 2 (disk 1) starts */
static uint32_t failed_status;          /* REG_INTERRUPT when wait_for last failed; 0 = timeout */

static uint32_t reg(uint32_t offset) { return mmio_read(base + offset); }
static void set_reg(uint32_t offset, uint32_t value) { mmio_write(base + offset, value); }

/* Time limits use the generic timer's counter (CNTPCT_EL0, CNTFRQ_EL0 ticks per second). */
static uint64_t deadline(uint32_t ms)
{
    return read_sysreg(cntpct_el0) + read_sysreg(cntfrq_el0) * ms / 1000;
}

static bool past(uint64_t when) { return read_sysreg(cntpct_el0) >= when; }

/* Waits until any of the bits is set in REG_INTERRUPT (and clears them); false on an error
 * (the command and data lines are then reset) or a timeout. */
static bool wait_for(uint32_t bits)
{
    uint64_t limit = deadline(WAIT_MS);
    while (!past(limit)) {
        uint32_t status = reg(REG_INTERRUPT);
        if (status & INT_ERROR) {
            failed_status = status;
            set_reg(REG_INTERRUPT, INT_ALL);
            set_reg(REG_CONTROL, reg(REG_CONTROL) | RESET_LINES);
            while (reg(REG_CONTROL) & RESET_LINES)
                ;
            return false;
        }
        if (status & bits) {
            set_reg(REG_INTERRUPT, status & bits);
            return true;
        }
    }
    failed_status = 0;
    return false;
}

/* Sends one command; data transfers (one block) are set up here and finished by the caller. */
static bool command(uint32_t index, uint32_t arg, uint32_t flags, uint32_t mode)
{
    uint32_t inhibit = STATE_CMD_INHIBIT | (flags & CMD_DATA ? STATE_DATA_INHIBIT : 0);
    uint64_t limit = deadline(WAIT_MS);
    while (reg(REG_STATE) & inhibit)
        if (past(limit))
            return false;
    if (flags & CMD_DATA)
        set_reg(REG_BLOCK, SECTOR_SIZE | 1 << 16);
    set_reg(REG_INTERRUPT, INT_ALL);
    set_reg(REG_ARG, arg);
    set_reg(REG_COMMAND, (index << 8 | flags) << 16 | mode);
    return wait_for(INT_CMD_DONE);
}

static bool app_command(uint32_t index, uint32_t arg, uint32_t flags)
{
    return command(CMD_APP, rca << 16, RESP_48 | CMD_CRC_CHECK | CMD_INDEX_CHECK, 0) &&
           command(index, arg, flags, 0);
}

/* Card clock = base / (2 * divider); divider 0 = base itself (SDHCI 3.0 "10-bit divided"). */
static bool set_clock(uint32_t base_hz, uint32_t hz)
{
    uint32_t div = base_hz <= hz ? 0 : (base_hz + 2 * hz - 1) / (2 * hz);
    uint32_t control = reg(REG_CONTROL) & ~(CLOCK_DIV_MASK | CLOCK_CARD_ON);
    set_reg(REG_CONTROL, control);
    control |= ((div & 0xFF) << 8) | ((div >> 8 & 3) << 6) | CLOCK_INTERNAL_ON | TIMEOUT_MAX;
    set_reg(REG_CONTROL, control);
    for (int i = 0; !(reg(REG_CONTROL) & CLOCK_STABLE); i++)
        if (i == TIMEOUT)
            return false;
    set_reg(REG_CONTROL, control | CLOCK_CARD_ON);
    return true;
}

static bool init_card(uint32_t base_hz)
{
    set_reg(REG_CONTROL, RESET_ALL);
    for (int i = 0; reg(REG_CONTROL) & RESET_ALL; i++)
        if (i == TIMEOUT)
            return false;
    set_reg(REG_HOST, POWER_ON_3V3);
    set_reg(REG_INT_ENABLE, INT_ALL);
    if (!set_clock(base_hz, INIT_HZ) || !command(CMD_GO_IDLE, 0, RESP_NONE, 0))
        return false;
    /* CMD8 is answered only by SD 2.0+ cards, which may be high capacity */
    bool v2 = command(CMD_SEND_IF_COND, IF_COND_3V3, RESP_48 | CMD_CRC_CHECK | CMD_INDEX_CHECK, 0) &&
              (reg(REG_RESPONSE) & 0xFFF) == IF_COND_3V3;
    rca = 0;
    uint32_t ocr = 0;
    for (int i = 0; !(ocr & OCR_READY); i++) {
        if (i == OP_COND_TRIES || !app_command(ACMD_SEND_OP_COND, OCR_3V3 | (v2 ? OCR_HCS : 0), RESP_48))
            return false;
        ocr = reg(REG_RESPONSE);
    }
    block_addressed = ocr & OCR_HCS;
    if (!command(CMD_ALL_SEND_CID, 0, RESP_136 | CMD_CRC_CHECK, 0) ||
        !command(CMD_SEND_RCA, 0, RESP_48 | CMD_CRC_CHECK | CMD_INDEX_CHECK, 0))
        return false;
    rca = reg(REG_RESPONSE) >> 16;
    /* R1b: while the card holds the data line busy the controller sets STATE_DATA_INHIBIT,
     * which the next data command waits for (command()). */
    return command(CMD_SELECT, rca << 16, RESP_48_BUSY | CMD_CRC_CHECK | CMD_INDEX_CHECK, 0) &&
           set_clock(base_hz, TRANSFER_HZ);
}

static bool transfer(uint64_t lba, void *buf, bool write)
{
    uint32_t address = block_addressed ? lba : lba * SECTOR_SIZE;
    failed_status = 0;
    if (!command(write ? CMD_WRITE_BLOCK : CMD_READ_BLOCK, address,
                 RESP_48 | CMD_CRC_CHECK | CMD_INDEX_CHECK | CMD_DATA, write ? 0 : MODE_READ) ||
        !wait_for(write ? INT_WRITE_READY : INT_READ_READY))
        return false;
    uint32_t *words = buf;     /* With the MMU on, RAM allows unaligned words: any buffer works */
    for (int i = 0; i < WORDS; i++) {
        if (write)
            set_reg(REG_DATA, words[i]);
        else
            words[i] = reg(REG_DATA);
    }
    return wait_for(INT_DATA_DONE);
}

/* Waits until the card reports "ready for data" (CMD13, SEND_STATUS). */
static bool card_ready(void)
{
    for (int i = 0; i < TIMEOUT; i++) {
        if (!command(CMD_SEND_STATUS, rca << 16, RESP_48 | CMD_CRC_CHECK | CMD_INDEX_CHECK, 0))
            return false;
        if (reg(REG_RESPONSE) & STATUS_READY)
            return true;
    }
    return false;
}

/* On a real Pi 4 a block sometimes arrives damaged (data CRC / end bit error). Asking again
 * at once failed every time; asking the card's status and waiting a moment first worked every
 * time (23 of 23, measured 2026-12-12). Why the bus needs that pause we have not found out.
 * QEMU's card never fails. If all tries fail, say what the controller reported. */
static bool transfer_tries(uint64_t lba, void *buf, bool write)
{
    for (int i = 0; i < TRANSFER_TRIES; i++) {
        if (transfer(lba, buf, write))
            return true;
        card_ready();
        uint64_t until = deadline(RETRY_WAIT_MS);
        while (!past(until))
            ;
    }
    kprintf("sd: %s of sector %lu failed, interrupt 0x%x (0 = timeout)\n",
            write ? "write" : "read", lba, failed_status);
    return false;
}

/* Finds the card (EMMC2, then EMMC) and the user partition. Called once, at the first access. */
static void sd_init(void)
{
    static bool tried;
    if (tried)
        return;
    tried = true;
    const uint64_t controllers[] = { EMMC2_BASE, EMMC_BASE };
    for (int i = 0; i < 2 && !base; i++) {
        base = controllers[i];
        uint32_t base_hz = CAPS_BASE_CLOCK(reg(REG_CAPS)) * 1000000;
        if (base_hz == 0)                       /* EMMC2 leaves it to the firmware */
            base_hz = mailbox_clock_rate(CLOCK_ID_EMMC2);
        if (!base_hz || !init_card(base_hz))
            base = 0;
    }
    uint8_t mbr[SECTOR_SIZE] __attribute__((aligned(4)));
    if (base && transfer_tries(0, mbr, false))
        user_lba = mbr[MBR_PART2_LBA] | mbr[MBR_PART2_LBA + 1] << 8 |
                   mbr[MBR_PART2_LBA + 2] << 16 | (uint32_t)mbr[MBR_PART2_LBA + 3] << 24;
}

/* disk 0 = the whole card, disk 1 = partition 2 (absent if the card has none). */
static bool locate(int disk, uint64_t *lba)
{
    sd_init();
    if (!base || (disk == 1 && !user_lba))
        return false;
    if (disk == 1)
        *lba += user_lba;
    return disk == 0 || disk == 1;
}

bool arch_disk_read(int disk, uint64_t lba, void *buf)
{
    return locate(disk, &lba) && transfer_tries(lba, buf, false);
}

bool arch_disk_write(int disk, uint64_t lba, const void *buf)
{
    return locate(disk, &lba) && transfer_tries(lba, (void *)buf, true);
}

/* A card stores a written block before it reports "ready for data" again (cards with a write
 * cache keep it off unless told otherwise), so waiting for that is the write barrier. */
bool arch_disk_flush(int disk)
{
    uint64_t lba = 0;
    return locate(disk, &lba) && card_ready();
}
