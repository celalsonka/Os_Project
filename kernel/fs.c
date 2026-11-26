/*
 * fs.c — Dosya sistemi (biçim: include/fs_format.h).
 *
 * Aynı biçimde iki bölüm bağlanır: açılış diskindeki salt okunur "sistem" bölümü ve ikinci
 * diskteki yazılabilir "kullanici" bölümü. Bağlarken dosya tablosu ve blok bitmap'i belleğe
 * alınır (birkaç KiB); okumalar tablodan, değişiklikler önce bellekte yapılıp diske yazılır.
 *
 * Yazma "kopyala, sonra değiştir" ile yapılır; dosyanın eski hali en son bırakılır:
 *   1) yeni içerik BOŞ bloklara yazılır        3) tablo girdisi yeni bloklara çevrilir
 *   2) bu bloklar bitmap'te dolu işaretlenir     4) eski bloklar bitmap'te boşaltılır
 * Elektrik herhangi iki adım arasında kesilirse dosya ya eski ya yeni haliyle durur; en kötü
 * ihtimal bitmap'te dolu görünen ama kullanılmayan bloklardır (sızıntı), bozuk dosya değil.
 *
 * Disk erişimi kesmeler kapalıyken yapılır (sistem çağrıları da öyle çalışır): iki görev
 * aynı anda tabloyu değiştiremez. Bedeli, disk işlemi sürerken kesmelerin gecikmesidir.
 */
#include "fs.h"

#include <stdbool.h>
#include <stdint.h>

#include "arch.h"
#include "fs_format.h"
#include "kprintf.h"
#include "string.h"

struct volume {
    const char *name;
    int disk;
    uint64_t base;                  /* Bölümün diskteki ilk sektörü */
    bool writable;
    bool mounted;
    struct fs_super super;
    struct fs_entry table[FS_MAX_FILES];
    uint8_t bitmap[FS_MAX_BITMAP_BLOCKS * FS_BLOCK_SIZE];
};

enum { SYSTEM, USER, VOLUME_COUNT };
static struct volume volumes[VOLUME_COUNT] = {
    [SYSTEM] = { .name = "sistem", .disk = 0, .base = FS_LBA },
    [USER] = { .name = "kullanici", .disk = 1, .base = 0, .writable = true },
};

static bool read_block(const struct volume *v, uint32_t block, void *buf)
{
    return arch_disk_read(v->disk, v->base + block, buf);
}

static bool write_block(const struct volume *v, uint32_t block, const void *buf)
{
    return arch_disk_write(v->disk, v->base + block, buf);
}

static bool is_used(const struct volume *v, uint32_t block)
{
    return v->bitmap[block / 8] & (1 << (block % 8));
}

static void mark(struct volume *v, uint32_t start, uint32_t count, bool used)
{
    for (uint32_t b = start; b < start + count; b++) {
        if (used)
            v->bitmap[b / 8] |= 1 << (b % 8);
        else
            v->bitmap[b / 8] &= ~(1 << (b % 8));
    }
}

static bool mount(struct volume *v)
{
    uint8_t block[FS_BLOCK_SIZE];
    const struct fs_super *s = &v->super;
    if (!read_block(v, 0, block))
        return false;
    memcpy(&v->super, block, sizeof(v->super));
    if (s->magic != FS_MAGIC || s->bitmap_blocks == 0 || s->bitmap_blocks > FS_MAX_BITMAP_BLOCKS ||
        s->block_count > s->bitmap_blocks * FS_BITS_PER_BLOCK ||
        s->data_start != FS_BITMAP_START + s->bitmap_blocks)
        return false;
    for (uint32_t i = 0; i < FS_TABLE_BLOCKS; i++)
        if (!read_block(v, FS_TABLE_START + i, (uint8_t *)v->table + i * FS_BLOCK_SIZE))
            return false;
    for (uint32_t i = 0; i < s->bitmap_blocks; i++)
        if (!read_block(v, FS_BITMAP_START + i, v->bitmap + i * FS_BLOCK_SIZE))
            return false;
    for (int i = 0; i < FS_MAX_FILES; i++)      /* Diske güvenme: adlar hep sonlanmış olsun */
        v->table[i].name[FS_NAME_MAX - 1] = '\0';
    return v->mounted = true;
}

static int find(const struct volume *v, const char *name)
{
    for (int i = 0; i < FS_MAX_FILES; i++)
        if (v->table[i].name[0] && strcmp(v->table[i].name, name) == 0)
            return i;
    return -1;
}

/* Önce kullanıcı bölümünde, sonra sistem bölümünde arar. */
static const struct fs_entry *locate(const char *name, struct volume **where)
{
    for (int i = USER; i >= SYSTEM; i--) {
        int index = volumes[i].mounted ? find(&volumes[i], name) : -1;
        if (index >= 0) {
            *where = &volumes[i];
            return &volumes[i].table[index];
        }
    }
    return NULL;
}

void fs_init(void)
{
    for (int i = 0; i < VOLUME_COUNT; i++) {
        struct volume *v = &volumes[i];
        kprintf("Disk: %s bölümü %s\n", v->name, mount(v) ? "bağlandı" : "bulunamadı");
    }
}

long fs_size(const char *name)
{
    struct volume *v;
    uint64_t irq = arch_irq_save();
    const struct fs_entry *e = locate(name, &v);
    long size = e ? (long)e->size : -1;
    arch_irq_restore(irq);
    return size;
}

long fs_read(const char *name, void *buf, size_t max)
{
    struct volume *v;
    uint8_t block[FS_BLOCK_SIZE];
    uint64_t irq = arch_irq_save();
    const struct fs_entry *e = locate(name, &v);
    long result = -1;
    if (e) {
        size_t size = e->size < max ? e->size : max;
        size_t done = 0;
        for (uint32_t b = e->start; done < size; b++, done += FS_BLOCK_SIZE) {
            size_t part = size - done < FS_BLOCK_SIZE ? size - done : FS_BLOCK_SIZE;
            if (!read_block(v, b, block))
                break;
            memcpy((uint8_t *)buf + done, block, part);
        }
        result = done >= size ? (long)size : -1;
    }
    arch_irq_restore(irq);
    return result;
}

static bool write_bitmap(const struct volume *v)
{
    for (uint32_t i = 0; i < v->super.bitmap_blocks; i++)
        if (!write_block(v, FS_BITMAP_START + i, v->bitmap + i * FS_BLOCK_SIZE))
            return false;
    return true;
}

/* Girdinin bulunduğu tablo bloğunu diske yazar. */
static bool write_entry(const struct volume *v, int index)
{
    uint32_t block = (uint32_t)index * sizeof(struct fs_entry) / FS_BLOCK_SIZE;
    return write_block(v, FS_TABLE_START + block, (const uint8_t *)v->table + block * FS_BLOCK_SIZE);
}

/* count ardışık boş blok arar (ilk uyan); bulamazsa 0 (blok 0 hep süper bloktur). */
static uint32_t find_free_run(const struct volume *v, uint32_t count)
{
    uint32_t run = 0;
    for (uint32_t b = v->super.data_start; b < v->super.block_count; b++) {
        run = is_used(v, b) ? 0 : run + 1;
        if (run == count)
            return b - count + 1;
    }
    return 0;
}

static bool valid_name(const char *name)
{
    size_t len = strlen(name);
    for (size_t i = 0; i < len; i++)
        if ((uint8_t)name[i] <= ' ')        /* Boşluk ve kontrol karakteri yok */
            return false;
    return len > 0 && len < FS_NAME_MAX;
}

static const char *write_locked(struct volume *v, const char *name, const uint8_t *data, size_t size)
{
    int index = find(v, name);
    for (int i = 0; index < 0 && i < FS_MAX_FILES; i++)     /* Yeni dosya: ilk boş girdi */
        if (!v->table[i].name[0])
            index = i;
    if (index < 0)
        return "dosya tablosu dolu";

    uint32_t blocks = (uint32_t)((size + FS_BLOCK_SIZE - 1) / FS_BLOCK_SIZE);
    uint32_t start = blocks ? find_free_run(v, blocks) : 0;
    if (blocks && !start)
        return "diskte yeterli ardışık yer yok";

    uint8_t block[FS_BLOCK_SIZE];
    for (uint32_t i = 0; i < blocks; i++) {                 /* 1) içerik */
        size_t off = (size_t)i * FS_BLOCK_SIZE;
        size_t part = size - off < FS_BLOCK_SIZE ? size - off : FS_BLOCK_SIZE;
        memset(block, 0, sizeof(block));
        memcpy(block, data + off, part);
        if (!write_block(v, start + i, block))
            return "disk yazma hatası";
    }
    mark(v, start, blocks, true);                           /* 2) yeni bloklar dolu */
    struct fs_entry old = v->table[index];
    struct fs_entry *e = &v->table[index];                  /* 3) girdi */
    memset(e, 0, sizeof(*e));
    memcpy(e->name, name, strlen(name));
    e->size = (uint32_t)size;
    e->start = start;
    e->blocks = blocks;
    if (!write_bitmap(v) || !write_entry(v, index))
        return "disk yazma hatası";
    if (old.name[0] && old.blocks) {                        /* 4) eski bloklar boş */
        mark(v, old.start, old.blocks, false);
        if (!write_bitmap(v))
            return "disk yazma hatası";
    }
    return NULL;
}

const char *fs_write(const char *name, const void *data, size_t size)
{
    struct volume *v = &volumes[USER];
    if (!v->mounted)
        return "kullanıcı diski yok";
    if (!valid_name(name))
        return "geçersiz dosya adı";
    uint64_t irq = arch_irq_save();
    const char *error = write_locked(v, name, data, size);
    arch_irq_restore(irq);
    return error;
}

const char *fs_delete(const char *name)
{
    struct volume *v = &volumes[USER];
    const char *error = NULL;
    uint64_t irq = arch_irq_save();
    int index = v->mounted ? find(v, name) : -1;
    if (index < 0) {
        struct volume *where;
        error = locate(name, &where) ? "sistem dosyaları silinemez" : "dosya yok";
    } else {
        struct fs_entry old = v->table[index];
        memset(&v->table[index], 0, sizeof(old));
        mark(v, old.start, old.blocks, false);
        if (!write_entry(v, index) || !write_bitmap(v))    /* Önce girdi: sızıntı olur, bozulma değil */
            error = "disk yazma hatası";
    }
    arch_irq_restore(irq);
    return error;
}

void fs_list(void)
{
    uint64_t irq = arch_irq_save();
    for (int i = 0; i < VOLUME_COUNT; i++) {
        const struct volume *v = &volumes[i];
        if (!v->mounted)
            continue;
        uint32_t free_blocks = 0;
        for (uint32_t b = v->super.data_start; b < v->super.block_count; b++)
            free_blocks += !is_used(v, b);
        kprintf("%s (%s, %u KiB boş):\n", v->name, v->writable ? "yazılabilir" : "salt okunur",
                free_blocks * FS_BLOCK_SIZE / 1024);
        for (int f = 0; f < FS_MAX_FILES; f++)
            if (v->table[f].name[0])
                kprintf("  %-20s %6u bayt\n", v->table[f].name, v->table[f].size);
    }
    arch_irq_restore(irq);
}
