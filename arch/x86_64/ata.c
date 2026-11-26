/*
 * ata.c — ATA (IDE) diskten PIO modunda sektör okuma.
 *
 * PIO (Programmed I/O): veriyi işlemci port üzerinden 16'şar bit kendisi okur (DMA yok).
 * Yavaş ama en basit yöntem. Birincil kanaldaki ana (master) disk kullanılır: QEMU'nun
 * "pc" makinesinde açılış diskimiz (os.img) budur. Kesme kullanılmaz, durum yazmacı
 * yoklanır. Adresleme LBA28: en çok 2^28 sektör (128 GiB).
 * Kaynak: OSDev "ATA PIO Mode".
 */
#include "arch.h"
#include "x86_64.h"

#define ATA_DATA        0x1F0
#define ATA_SECTOR_COUNT 0x1F2
#define ATA_LBA_LOW     0x1F3
#define ATA_LBA_MID     0x1F4
#define ATA_LBA_HIGH    0x1F5
#define ATA_DRIVE       0x1F6
#define ATA_STATUS      0x1F7   /* okurken durum, yazarken komut */
#define ATA_CONTROL     0x3F6

#define DRIVE_MASTER_LBA 0xE0   /* bit 6 = LBA modu, bit 4 = 0: ana disk */
#define CONTROL_NO_IRQ  0x02    /* nIEN: disk kesme üretmesin */
#define CMD_READ_SECTORS 0x20
#define STATUS_ERR      0x01
#define STATUS_DRQ      0x08    /* Veri aktarıma hazır */
#define STATUS_FAULT    0x20
#define STATUS_BUSY     0x80
#define NO_DEVICE       0xFF    /* Bağlı cihaz yoksa veri yolu "yüzer": hep 1 okunur */
#define TIMEOUT         1000000
#define LBA28_LIMIT     (1u << 28)

/* Disk meşgul değilken durumu döndürür; zaman aşımı ya da cihaz yoksa NO_DEVICE. */
static uint8_t wait_not_busy(void)
{
    for (int i = 0; i < TIMEOUT; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == NO_DEVICE)
            break;
        if (!(status & STATUS_BUSY))
            return status;
        cpu_relax();
    }
    return NO_DEVICE;
}

bool arch_disk_read(uint64_t lba, void *buf)
{
    if (lba >= LBA28_LIMIT)
        return false;
    outb(ATA_CONTROL, CONTROL_NO_IRQ);
    outb(ATA_DRIVE, DRIVE_MASTER_LBA | ((lba >> 24) & 0x0F));
    for (int i = 0; i < 4; i++)     /* Disk seçimi ~400 ns sürer: durumu 4 kez okuyarak bekle */
        inb(ATA_STATUS);
    if (wait_not_busy() == NO_DEVICE)
        return false;

    outb(ATA_SECTOR_COUNT, 1);
    outb(ATA_LBA_LOW, lba & 0xFF);
    outb(ATA_LBA_MID, (lba >> 8) & 0xFF);
    outb(ATA_LBA_HIGH, (lba >> 16) & 0xFF);
    outb(ATA_STATUS, CMD_READ_SECTORS);

    uint8_t status = wait_not_busy();
    if (status == NO_DEVICE || (status & (STATUS_ERR | STATUS_FAULT)) || !(status & STATUS_DRQ))
        return false;
    uint64_t words = 256;               /* 512 bayt = 256 x 16 bit */
    __asm__ volatile("rep insw" : "+D"(buf), "+c"(words) : "d"(ATA_DATA) : "memory");
    return true;
}
