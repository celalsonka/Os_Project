/*
 * ata.c — ATA (IDE) disk driver: reading and writing sectors in PIO mode.
 *
 * PIO (Programmed I/O): the CPU moves the data itself, 16 bits at a time, through an I/O
 * port (no DMA). Slow but the simplest method. Both disks of the primary channel are used:
 *   disk 0 = master : boot disk build/os.img (loader, kernel, system volume)
 *   disk 1 = slave  : user disk user.img
 * No interrupts: the status register is polled. Addressing is LBA28 (at most 2^28 sectors).
 * Writes may sit in the drive's cache; arch_disk_flush is a barrier that makes them durable.
 * Sources: xv6 ide.c (command order, drive select, presence check); ATA/ATAPI-6 (FLUSH CACHE).
 */
#include "arch.h"
#include "x86_64.h"

#define ATA_DATA         0x1F0
#define ATA_SECTOR_COUNT 0x1F2
#define ATA_LBA_LOW      0x1F3
#define ATA_LBA_MID      0x1F4
#define ATA_LBA_HIGH     0x1F5
#define ATA_DRIVE        0x1F6
#define ATA_STATUS       0x1F7  /* status when read, command when written */
#define ATA_CONTROL      0x3F6

#define DRIVE_LBA        0xE0   /* bit 6 = LBA mode; bit 4 = drive (0 master, 1 slave) */
#define CONTROL_NO_IRQ   0x02   /* nIEN: the drive must not raise interrupts */
#define CMD_READ         0x20
#define CMD_WRITE        0x30
#define CMD_FLUSH_CACHE  0xE7
#define STATUS_ERR       0x01
#define STATUS_DRQ       0x08   /* Data ready to transfer */
#define STATUS_FAULT     0x20
#define STATUS_BUSY      0x80
#define TIMEOUT          1000000
#define LBA28_LIMIT      (1u << 28)
#define SECTOR_WORDS     256    /* 512 bytes = 256 x 16 bits */

/* Waits until the drive is not busy and returns its status; -1 on error or if there is no
 * drive (an absent drive reads as 0 in QEMU/xv6, or 0xFF on a floating bus). */
static int wait_ready(void)
{
    for (int i = 0; i < TIMEOUT; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == 0 || status == 0xFF)
            return -1;
        if (!(status & STATUS_BUSY))
            return (status & (STATUS_ERR | STATUS_FAULT)) ? -1 : status;
        cpu_relax();
    }
    return -1;
}

static bool select_drive(int disk, uint64_t lba)
{
    if (disk < 0 || disk > 1 || lba >= LBA28_LIMIT)
        return false;
    outb(ATA_CONTROL, CONTROL_NO_IRQ);
    outb(ATA_DRIVE, DRIVE_LBA | (disk << 4) | ((lba >> 24) & 0x0F));
    for (int i = 0; i < 4; i++)     /* Selecting a drive takes ~400 ns: read the status 4 times */
        inb(ATA_STATUS);
    return wait_ready() >= 0;
}

/* Sends a one-sector transfer command and waits until the drive is ready for the data. */
static bool start_transfer(int disk, uint64_t lba, uint8_t command)
{
    if (!select_drive(disk, lba))
        return false;
    outb(ATA_SECTOR_COUNT, 1);
    outb(ATA_LBA_LOW, lba & 0xFF);
    outb(ATA_LBA_MID, (lba >> 8) & 0xFF);
    outb(ATA_LBA_HIGH, (lba >> 16) & 0xFF);
    outb(ATA_STATUS, command);
    int status = wait_ready();
    return status >= 0 && (status & STATUS_DRQ);
}

bool arch_disk_read(int disk, uint64_t lba, void *buf)
{
    if (!start_transfer(disk, lba, CMD_READ))
        return false;
    uint64_t words = SECTOR_WORDS;
    __asm__ volatile("rep insw" : "+D"(buf), "+c"(words) : "d"(ATA_DATA) : "memory");
    return true;
}

bool arch_disk_write(int disk, uint64_t lba, const void *buf)
{
    if (!start_transfer(disk, lba, CMD_WRITE))
        return false;
    const uint16_t *words = buf;
    for (int i = 0; i < SECTOR_WORDS; i++)  /* One outw at a time: rep outsw can be too fast */
        __asm__ volatile("outw %0, %1" : : "a"(words[i]), "Nd"((uint16_t)ATA_DATA));
    return wait_ready() >= 0;
}

bool arch_disk_flush(int disk)
{
    if (!select_drive(disk, 0))
        return false;
    outb(ATA_STATUS, CMD_FLUSH_CACHE);
    return wait_ready() >= 0;
}
