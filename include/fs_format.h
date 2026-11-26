/*
 * fs_format.h — Dosya sisteminin diskteki biçimi (çekirdek ve tools/fsutil.c ortak kullanır).
 *
 * Bilerek en basit tasarım: dizin yok, tek düz dosya tablosu, her dosya ARDIŞIK bloklarda.
 *
 *   blok 0                     süper blok: sihirli sayı ve bölgelerin yeri
 *   blok 1 .. 8                dosya tablosu: 64 girdi x 64 bayt
 *   blok 9 .. 9+bitmap-1       blok bitmap'i: bit i = blok i kullanımda (meta veri dahil)
 *   data_start ..              dosya içerikleri
 *
 * Blok = sektör = 512 bayt. Tüm sayılar little-endian. Girdinin adı boşsa girdi boştur.
 * Ardışık yerleşim sayesinde dosyanın yeri iki sayıdır (ilk blok, blok sayısı); bedeli,
 * büyüyen dosyanın yeni bir boş alana taşınması ve diskin zamanla parçalanmasıdır.
 */
#ifndef FS_FORMAT_H
#define FS_FORMAT_H

#include <stdint.h>

#define FS_MAGIC         0x31534642u    /* "BFS1" */
#define FS_BLOCK_SIZE    512
#define FS_NAME_MAX      48             /* '\0' dahil */
#define FS_MAX_FILES     64
#define FS_TABLE_START   1
#define FS_TABLE_BLOCKS  (FS_MAX_FILES * 64 / FS_BLOCK_SIZE)
#define FS_BITMAP_START  (FS_TABLE_START + FS_TABLE_BLOCKS)
#define FS_BITS_PER_BLOCK (FS_BLOCK_SIZE * 8)
#define FS_MAX_BITMAP_BLOCKS 8          /* En çok 8 x 4096 blok = 16 MiB */

struct fs_super {
    uint32_t magic;
    uint32_t block_count;       /* Bölümün toplam blok sayısı */
    uint32_t bitmap_blocks;
    uint32_t data_start;        /* İlk veri bloğu */
};

struct fs_entry {
    char name[FS_NAME_MAX];
    uint32_t size;              /* Bayt */
    uint32_t start;             /* İlk blok (boş dosyada 0) */
    uint32_t blocks;
    uint32_t reserved;
};

_Static_assert(sizeof(struct fs_entry) == 64, "girdi 64 bayt");

#endif
