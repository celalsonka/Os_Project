/*
 * fs.c — Tar arşivinden salt okunur dosya sistemi.
 *
 * Tar, dosyaları art arda dizen en basit arşiv biçimidir: her dosya için 512 baytlık bir
 * başlık (ad, boyut...) ve ardından 512'ye tamamlanmış içerik. Arşiv iki sıfır blokla biter.
 * Dizin, izin, yazma yok; bu çekirdeğin ihtiyacı "diskten programı ve dosyayı okumak".
 * Makefile arşivi (build/disk.tar) disk imajında FS_LBA sektörüne koyar.
 * Kaynak: POSIX "ustar" biçimi (pax belgesi); OSDev "USTAR".
 */
#include "fs.h"

#include "arch.h"
#include "heap.h"
#include "string.h"

#define SECTOR_SIZE   512
#define MAX_FILES     32
#define TAR_NAME      0             /* Başlık alanlarının ofsetleri */
#define TAR_SIZE      124           /* Boyut: 12 baytlık sekizlik (octal) metin */
#define TAR_TYPE      156
#define TAR_MAGIC     257           /* "ustar" */
#define TYPE_FILE     '0'

static struct file files[MAX_FILES];
static size_t file_count;

static uint32_t parse_octal(const uint8_t *s, int len)
{
    uint32_t value = 0;
    for (int i = 0; i < len && s[i] >= '0' && s[i] <= '7'; i++)
        value = value * 8 + (s[i] - '0');
    return value;
}

bool fs_init(void)
{
    uint8_t header[SECTOR_SIZE];
    uint64_t lba = FS_LBA;
    file_count = 0;
    while (file_count < MAX_FILES) {
        if (!arch_disk_read(lba, header))
            return false;
        if (header[TAR_NAME] == '\0')       /* Sıfır blok: arşiv sonu */
            break;
        if (memcmp(header + TAR_MAGIC, "ustar", 5) != 0)
            return false;
        uint32_t size = parse_octal(header + TAR_SIZE, 12);
        if (header[TAR_TYPE] == TYPE_FILE || header[TAR_TYPE] == '\0') {
            struct file *f = &files[file_count++];
            memcpy(f->name, header + TAR_NAME, sizeof(f->name) - 1);   /* Ad 100 bayt, '\0' olmayabilir */
            f->name[sizeof(f->name) - 1] = '\0';
            f->size = size;
            f->lba = lba + 1;
        }
        lba += 1 + (size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    }
    return true;
}

const struct file *fs_file(size_t i)
{
    return i < file_count ? &files[i] : NULL;
}

const struct file *fs_find(const char *name)
{
    for (size_t i = 0; i < file_count; i++)
        if (strcmp(files[i].name, name) == 0)
            return &files[i];
    return NULL;
}

void *fs_read(const struct file *f)
{
    uint32_t sectors = (f->size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    uint8_t *data = kmalloc((size_t)sectors * SECTOR_SIZE + 1);
    if (!data)
        return NULL;
    for (uint32_t i = 0; i < sectors; i++) {
        if (!arch_disk_read(f->lba + i, data + i * SECTOR_SIZE)) {
            kfree(data);
            return NULL;
        }
    }
    data[f->size] = '\0';
    return data;
}
