/*
 * ata.c — ATA (IDE) disk sürücüsü: PIO modunda sektör okuma ve yazma.
 *
 * PIO (Programmed I/O): veriyi işlemci port üzerinden 16'şar bit kendisi taşır (DMA yok).
 * Yavaş ama en basit yöntem. Birincil kanaldaki iki disk kullanılır:
 *   disk 0 = ana (master)     : açılış diski os.img (yükleyici, kernel, sistem dosyaları)
 *   disk 1 = yardımcı (slave) : kullanıcı diski (kullanici.img)
 * Kesme kullanılmaz, durum yazmacı yoklanır. Adresleme LBA28: en çok 2^28 sektör (128 GiB).
 * Kaynak: xv6 ide.c (komut sırası, disk seçimi, disk varlığı); ATA/ATAPI-6 standardı (FLUSH CACHE).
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

#define DRIVE_LBA       0xE0    /* bit 6 = LBA modu; bit 4 = disk (0 ana, 1 yardımcı) */
#define CONTROL_NO_IRQ  0x02    /* nIEN: disk kesme üretmesin */
#define CMD_READ        0x20
#define CMD_WRITE       0x30
#define CMD_FLUSH_CACHE 0xE7    /* Diskin yazma önbelleğini kalıcı ortama boşalt */
#define STATUS_ERR      0x01
#define STATUS_DRQ      0x08    /* Veri aktarıma hazır */
#define STATUS_FAULT    0x20
#define STATUS_BUSY     0x80
#define TIMEOUT         1000000
#define LBA28_LIMIT     (1u << 28)
#define SECTOR_WORDS    256     /* 512 bayt = 256 x 16 bit */

/* Disk meşgul değilken durumu döndürür. Hata ya da cihaz yoksa -1: bağlı cihaz yokken
 * durum 0 (QEMU, xv6) ya da 0xFF ("yüzen" veri yolu) okunur. */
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

/* Diski ve sektörü seçip komutu gönderir. */
static bool start_command(int disk, uint64_t lba, uint8_t command)
{
    if (lba >= LBA28_LIMIT || disk < 0 || disk > 1)
        return false;
    outb(ATA_CONTROL, CONTROL_NO_IRQ);
    outb(ATA_DRIVE, DRIVE_LBA | (disk << 4) | ((lba >> 24) & 0x0F));
    for (int i = 0; i < 4; i++)     /* Disk seçimi ~400 ns sürer: durumu 4 kez okuyarak bekle */
        inb(ATA_STATUS);
    if (wait_ready() < 0)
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
    if (!start_command(disk, lba, CMD_READ))
        return false;
    uint64_t words = SECTOR_WORDS;
    __asm__ volatile("rep insw" : "+D"(buf), "+c"(words) : "d"(ATA_DATA) : "memory");
    return true;
}

/* Yazılan veri disk önbelleğinde bekleyebilir; FLUSH CACHE bitene kadar kalıcı değildir.
 * Her sektörden sonra boşaltmak yavaş ama dosya sisteminin yazma sırasını garanti eder. */
bool arch_disk_write(int disk, uint64_t lba, const void *buf)
{
    if (!start_command(disk, lba, CMD_WRITE))
        return false;
    const uint16_t *words = buf;
    for (int i = 0; i < SECTOR_WORDS; i++)  /* Tek tek outw: rep outsw bazı disklerde fazla hızlı */
        __asm__ volatile("outw %0, %1" : : "a"(words[i]), "Nd"((uint16_t)ATA_DATA));
    if (wait_ready() < 0)
        return false;
    outb(ATA_STATUS, CMD_FLUSH_CACHE);
    return wait_ready() >= 0;
}
