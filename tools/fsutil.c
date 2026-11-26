/*
 * fsutil.c — Dosya sistemi imajı aracı (ANA MAKİNEDE çalışır; işletim sistemine girmez).
 *
 *   fsutil olustur <imaj> <blok_sayısı> [dosya ...]   boş bölüm oluşturur, dosyaları ekler
 *   fsutil listele <imaj>                             dosyaları listeler
 *   fsutil oku <imaj> <ad>                            dosyanın içeriğini yazar
 *
 * Biçim include/fs_format.h'tadır; çekirdek (kernel/fs.c) aynı başlığı kullanır.
 * Dosyalar ardışık yerleştirilir; ad olarak dosyanın yolundaki son parça alınır.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs_format.h"

static struct fs_super super;
static struct fs_entry table[FS_MAX_FILES];
static unsigned char bitmap[FS_MAX_BITMAP_BLOCKS * FS_BLOCK_SIZE];

static void die(const char *message, const char *detail)
{
    fprintf(stderr, "fsutil: %s%s%s\n", message, detail ? ": " : "", detail ? detail : "");
    exit(1);
}

static void mark_used(unsigned block)
{
    bitmap[block / 8] |= 1 << (block % 8);
}

static void write_at(FILE *f, unsigned block, const void *data, size_t size)
{
    if (fseek(f, (long)block * FS_BLOCK_SIZE, SEEK_SET) || fwrite(data, 1, size, f) != size)
        die("yazma hatası", NULL);
}

static void create(const char *image, unsigned blocks, int count, char **files)
{
    super.magic = FS_MAGIC;
    super.block_count = blocks;
    super.bitmap_blocks = (blocks + FS_BITS_PER_BLOCK - 1) / FS_BITS_PER_BLOCK;
    super.data_start = FS_BITMAP_START + super.bitmap_blocks;
    if (super.bitmap_blocks > FS_MAX_BITMAP_BLOCKS || blocks <= super.data_start)
        die("blok sayısı uygun değil", NULL);
    if (count > FS_MAX_FILES)
        die("çok fazla dosya", NULL);

    FILE *out = fopen(image, "wb");
    if (!out)
        die("açılamadı", image);
    for (unsigned b = 0; b < super.data_start; b++)
        mark_used(b);

    unsigned next = super.data_start;
    for (int i = 0; i < count; i++) {
        FILE *in = fopen(files[i], "rb");
        if (!in)
            die("okunamadı", files[i]);
        static unsigned char data[1 << 20];
        size_t size = fread(data, 1, sizeof(data), in);
        fclose(in);

        const char *name = strrchr(files[i], '/') ? strrchr(files[i], '/') + 1 : files[i];
        unsigned need = (unsigned)((size + FS_BLOCK_SIZE - 1) / FS_BLOCK_SIZE);
        if (strlen(name) >= FS_NAME_MAX || next + need > blocks)
            die("dosya sığmıyor ya da adı uzun", name);
        strcpy(table[i].name, name);
        table[i].size = (unsigned)size;
        table[i].start = need ? next : 0;
        table[i].blocks = need;
        write_at(out, next, data, size);
        for (unsigned b = 0; b < need; b++)
            mark_used(next + b);
        next += need;
    }

    unsigned char block[FS_BLOCK_SIZE] = { 0 };
    memcpy(block, &super, sizeof(super));
    write_at(out, 0, block, sizeof(block));
    write_at(out, FS_TABLE_START, table, sizeof(table));
    write_at(out, FS_BITMAP_START, bitmap, super.bitmap_blocks * FS_BLOCK_SIZE);
    memset(block, 0, sizeof(block));
    write_at(out, blocks - 1, block, sizeof(block));       /* İmajı tam boyuta getir */
    fclose(out);
}

static FILE *open_image(const char *image)
{
    FILE *f = fopen(image, "rb");
    if (!f || fread(&super, sizeof(super), 1, f) != 1 || super.magic != FS_MAGIC)
        die("geçerli bir imaj değil", image);
    if (fseek(f, FS_TABLE_START * FS_BLOCK_SIZE, SEEK_SET) || fread(table, sizeof(table), 1, f) != 1)
        die("dosya tablosu okunamadı", image);
    return f;
}

int main(int argc, char **argv)
{
    if (argc >= 4 && strcmp(argv[1], "olustur") == 0) {
        create(argv[2], (unsigned)strtoul(argv[3], NULL, 10), argc - 4, argv + 4);
    } else if (argc == 3 && strcmp(argv[1], "listele") == 0) {
        fclose(open_image(argv[2]));
        for (int i = 0; i < FS_MAX_FILES; i++)
            if (table[i].name[0])
                printf("%-24s %8u bayt  blok %u-%u\n", table[i].name, table[i].size,
                       table[i].start, table[i].start + table[i].blocks);
    } else if (argc == 4 && strcmp(argv[1], "oku") == 0) {
        FILE *f = open_image(argv[2]);
        for (int i = 0; i < FS_MAX_FILES; i++) {
            if (!table[i].name[0] || strcmp(table[i].name, argv[3]) != 0)
                continue;
            static unsigned char data[1 << 20];
            if (fseek(f, (long)table[i].start * FS_BLOCK_SIZE, SEEK_SET) ||
                fread(data, 1, table[i].size, f) != table[i].size)
                die("okunamadı", argv[3]);
            fwrite(data, 1, table[i].size, stdout);
            return 0;
        }
        die("dosya yok", argv[3]);
    } else {
        fprintf(stderr, "Kullanım: fsutil olustur <imaj> <blok> [dosya...] | listele <imaj> | oku <imaj> <ad>\n");
        return 1;
    }
    return 0;
}
