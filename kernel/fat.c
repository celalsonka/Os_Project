/*
 * fat.c — FAT16 file system driver (root directory, 8.3 names, read and write).
 *
 * A FAT16 volume is laid out as:
 *   boot sector (BPB) | reserved | FAT #1 | FAT #2 | root directory | data clusters ...
 * The data area is divided into clusters (here usually one 512-byte sector). The FAT is an
 * array with one 16-bit entry per cluster: 0 = free, otherwise the number of the file's next
 * cluster, >= 0xFFF8 = last cluster. A file is therefore a linked list of clusters whose
 * first cluster and size are stored in its 32-byte directory entry.
 *
 * On mount the FAT and the root directory are cached in memory (tens of KiB); changes are
 * made in the cache and the modified sectors are written back. A file is replaced in an
 * order that survives a power cut at any point (the old contents are released last):
 *   1) write the new contents into free clusters     3) point the directory entry at them
 *   2) link them in the FAT                          4) free the old clusters in the FAT
 * with a disk flush (write barrier) between the steps. The worst case is "lost" clusters
 * (marked used but unreachable, which fsck.fat repairs), never a corrupted file.
 * Disk access runs with interrupts disabled, like system calls: two tasks never modify the
 * cached tables at the same time.
 * Sources: Microsoft "FAT32 File System Specification" (fatgen103, also covers FAT16);
 * Wikipedia "Design of the FAT file system". Volumes are created by mkfs.fat (Makefile).
 */
#include "fs.h"

#include <stdbool.h>
#include <stdint.h>

#include "arch.h"
#include "heap.h"
#include "kprintf.h"
#include "string.h"

#define BPB_BYTES_PER_SECTOR    11      /* Boot sector field offsets (fatgen103 §3.1) */
#define BPB_SECTORS_PER_CLUSTER 13
#define BPB_RESERVED_SECTORS    14
#define BPB_FAT_COUNT           16
#define BPB_ROOT_ENTRIES        17
#define BPB_TOTAL_SECTORS_16    19
#define BPB_SECTORS_PER_FAT     22
#define BPB_TOTAL_SECTORS_32    32
#define BOOT_SIGNATURE          510     /* 0x55 0xAA */

#define FAT16_MIN_CLUSTERS 4085         /* Fewer clusters means FAT12, more than ... */
#define FAT16_MAX_CLUSTERS 65525        /* ... this means FAT32 (fatgen103 §3.5) */
#define FIRST_CLUSTER      2            /* Entries 0 and 1 of the FAT are reserved */
#define FAT_FREE           0x0000
#define FAT_END            0xFFFF
#define FAT_END_MIN        0xFFF8

#define ENTRY_END          0x00         /* First name byte: no more entries follow */
#define ENTRY_DELETED      0xE5
#define ATTR_VOLUME_LABEL  0x08
#define ATTR_DIRECTORY     0x10
#define ATTR_ARCHIVE       0x20
#define ATTR_LONG_NAME     0x0F         /* VFAT long-file-name piece; we use the 8.3 name */
#define FAT_DATE_2026_01_01 (((2026 - 1980) << 9) | (1 << 5) | 1)   /* No clock driver yet */

struct dirent {
    uint8_t name[11];                   /* 8 + 3 characters, space padded, upper case */
    uint8_t attr;
    uint8_t reserved[2];
    uint16_t create_time, create_date, access_date;
    uint16_t cluster_high;              /* Always 0 on FAT16 */
    uint16_t write_time, write_date;
    uint16_t cluster;
    uint32_t size;
} __attribute__((packed));
_Static_assert(sizeof(struct dirent) == 32, "FAT directory entries are 32 bytes");

struct volume {
    const char *name;
    int disk;
    uint64_t base;                      /* First sector of the volume on the disk */
    bool writable, mounted;
    uint32_t sectors_per_cluster, cluster_count;
    uint32_t fat_start, fat_sectors, fat_count;
    uint32_t root_start, root_sectors, root_entries;
    uint32_t data_start;
    uint16_t *fat;                      /* Cached FAT (first copy) */
    struct dirent *root;                /* Cached root directory */
    uint8_t fat_dirty[256 / 8];         /* Which FAT sectors must be written back */
};

enum { SYSTEM, USER, VOLUME_COUNT };
static struct volume volumes[VOLUME_COUNT] = {
    [SYSTEM] = { .name = "system", .disk = 0, .base = FS_LBA },
    [USER] = { .name = "user", .disk = 1, .base = 0, .writable = true },
};

static uint16_t read16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t read32(const uint8_t *p) { return read16(p) | (uint32_t)read16(p + 2) << 16; }

static bool read_sector(const struct volume *v, uint32_t sector, void *buf)
{
    return arch_disk_read(v->disk, v->base + sector, buf);
}

static bool write_sector(const struct volume *v, uint32_t sector, const void *buf)
{
    return arch_disk_write(v->disk, v->base + sector, buf);
}

static uint32_t cluster_sector(const struct volume *v, uint32_t cluster)
{
    return v->data_start + (cluster - FIRST_CLUSTER) * v->sectors_per_cluster;
}

static bool valid_cluster(const struct volume *v, uint32_t cluster)
{
    return cluster >= FIRST_CLUSTER && cluster < FIRST_CLUSTER + v->cluster_count;
}

/* ---------------- Mounting ---------------- */

static bool parse_boot_sector(struct volume *v, const uint8_t *bs)
{
    uint32_t total = read16(bs + BPB_TOTAL_SECTORS_16);
    if (total == 0)
        total = read32(bs + BPB_TOTAL_SECTORS_32);
    v->sectors_per_cluster = bs[BPB_SECTORS_PER_CLUSTER];
    v->fat_start = read16(bs + BPB_RESERVED_SECTORS);
    v->fat_count = bs[BPB_FAT_COUNT];
    v->fat_sectors = read16(bs + BPB_SECTORS_PER_FAT);
    v->root_entries = read16(bs + BPB_ROOT_ENTRIES);
    v->root_sectors = (v->root_entries * sizeof(struct dirent) + SECTOR_SIZE - 1) / SECTOR_SIZE;
    v->root_start = v->fat_start + v->fat_count * v->fat_sectors;
    v->data_start = v->root_start + v->root_sectors;
    if (read16(bs + BOOT_SIGNATURE) != 0xAA55 || read16(bs + BPB_BYTES_PER_SECTOR) != SECTOR_SIZE ||
        v->sectors_per_cluster == 0 || v->fat_count == 0 || v->root_entries == 0 ||
        v->fat_sectors == 0 || v->fat_sectors > sizeof(v->fat_dirty) * 8 || total <= v->data_start)
        return false;
    /* The type of a FAT volume is decided by its number of clusters, nothing else. */
    v->cluster_count = (total - v->data_start) / v->sectors_per_cluster;
    return v->cluster_count >= FAT16_MIN_CLUSTERS && v->cluster_count < FAT16_MAX_CLUSTERS &&
           v->cluster_count + FIRST_CLUSTER <= v->fat_sectors * SECTOR_SIZE / 2;
}

static bool mount(struct volume *v)
{
    uint8_t sector[SECTOR_SIZE];
    if (!read_sector(v, 0, sector) || !parse_boot_sector(v, sector))
        return false;
    v->fat = kmalloc(v->fat_sectors * SECTOR_SIZE);
    v->root = kmalloc(v->root_sectors * SECTOR_SIZE);
    if (!v->fat || !v->root)
        return false;
    for (uint32_t i = 0; i < v->fat_sectors; i++)
        if (!read_sector(v, v->fat_start + i, (uint8_t *)v->fat + i * SECTOR_SIZE))
            return false;
    for (uint32_t i = 0; i < v->root_sectors; i++)
        if (!read_sector(v, v->root_start + i, (uint8_t *)v->root + i * SECTOR_SIZE))
            return false;
    return v->mounted = true;
}

void fs_init(void)
{
    for (int i = 0; i < VOLUME_COUNT; i++) {
        struct volume *v = &volumes[i];
        kprintf("Disk: %s volume %s\n", v->name, mount(v) ? "mounted (FAT16)" : "not found");
    }
}

/* ---------------- Names and directory entries ---------------- */

/* "hello.c" -> "HELLO   C  ". Returns false if the name is not a valid 8.3 name. */
static bool to_short_name(const char *name, uint8_t out[11])
{
    memset(out, ' ', 11);
    int i = 0, limit = 8;
    for (const char *p = name; *p; p++) {
        char c = *p;
        if (c == '.' && limit == 8 && i > 0) {   /* Start of the extension */
            i = 8;
            limit = 11;
            continue;
        }
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        bool allowed = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!allowed || i == limit)
            return false;
        out[i++] = (uint8_t)c;
    }
    return i > 0;
}

/* "HELLO   C  " -> "hello.c" (out has room for 13 bytes). */
static void from_short_name(const uint8_t name[11], char *out)
{
    int n = 0;
    for (int i = 0; i < 11; i++) {
        if (i == 8 && name[8] != ' ')
            out[n++] = '.';
        if (name[i] != ' ')
            out[n++] = (char)(name[i] >= 'A' && name[i] <= 'Z' ? name[i] - 'A' + 'a' : name[i]);
    }
    out[n] = '\0';
}

static bool is_file(const struct dirent *e)
{
    return e->name[0] != ENTRY_END && e->name[0] != ENTRY_DELETED && e->attr != ATTR_LONG_NAME &&
           !(e->attr & (ATTR_VOLUME_LABEL | ATTR_DIRECTORY));
}

static int find(const struct volume *v, const uint8_t short_name[11])
{
    for (uint32_t i = 0; i < v->root_entries && v->root[i].name[0] != ENTRY_END; i++)
        if (is_file(&v->root[i]) && memcmp(v->root[i].name, short_name, 11) == 0)
            return (int)i;
    return -1;
}

/* Looks on the user volume first, then on the system volume. */
static const struct dirent *locate(const char *name, struct volume **where)
{
    uint8_t short_name[11];
    if (!to_short_name(name, short_name))
        return NULL;
    for (int i = USER; i >= SYSTEM; i--) {
        int index = volumes[i].mounted ? find(&volumes[i], short_name) : -1;
        if (index >= 0) {
            *where = &volumes[i];
            return &volumes[i].root[index];
        }
    }
    return NULL;
}

/* ---------------- Reading ---------------- */

long fs_size(const char *name)
{
    struct volume *v;
    uint64_t irq = arch_irq_save();
    const struct dirent *e = locate(name, &v);
    long size = e ? (long)e->size : -1;
    arch_irq_restore(irq);
    return size;
}

/* Reads at most max bytes from byte offset of the file. The chain is followed from its start
 * to the first cluster wanted: the FAT is in memory, so skipping costs no disk reads. */
static long read_chain(const struct volume *v, const struct dirent *e, uint8_t *buf,
                       uint64_t offset, size_t max)
{
    if (offset >= e->size)
        return 0;
    uint8_t sector[SECTOR_SIZE];
    uint32_t cluster_bytes = v->sectors_per_cluster * SECTOR_SIZE;
    size_t size = e->size - offset < max ? e->size - offset : max, done = 0;
    uint32_t cluster = e->cluster;
    for (uint64_t skip = offset / cluster_bytes; skip > 0; skip--) {
        if (!valid_cluster(v, cluster))         /* Damaged chain: stop instead of looping */
            return -1;
        cluster = v->fat[cluster];
    }
    uint32_t first = offset % cluster_bytes / SECTOR_SIZE;     /* Sector inside the first cluster */
    uint32_t from = offset % SECTOR_SIZE;                      /* Byte inside the first sector */
    while (done < size) {
        if (!valid_cluster(v, cluster))
            return -1;
        for (uint32_t s = first; s < v->sectors_per_cluster && done < size; s++) {
            size_t part = SECTOR_SIZE - from < size - done ? SECTOR_SIZE - from : size - done;
            if (!read_sector(v, cluster_sector(v, cluster) + s, sector))
                return -1;
            memcpy(buf + done, sector + from, part);
            done += part;
            from = 0;
        }
        first = 0;
        cluster = v->fat[cluster];
    }
    return (long)size;
}

long fs_read(const char *name, void *buf, uint64_t offset, size_t max)
{
    struct volume *v;
    uint64_t irq = arch_irq_save();
    const struct dirent *e = locate(name, &v);
    long result = e ? read_chain(v, e, buf, offset, max) : -1;
    arch_irq_restore(irq);
    return result;
}

/* ---------------- Writing ---------------- */

static void set_fat(struct volume *v, uint32_t cluster, uint16_t value)
{
    v->fat[cluster] = value;
    uint32_t sector = cluster * 2 / SECTOR_SIZE;
    v->fat_dirty[sector / 8] |= 1 << (sector % 8);
}

/* Writes the changed FAT sectors to every FAT copy, then flushes the disk. */
static bool write_fat(struct volume *v)
{
    for (uint32_t s = 0; s < v->fat_sectors; s++) {
        if (!(v->fat_dirty[s / 8] & (1 << (s % 8))))
            continue;
        for (uint32_t copy = 0; copy < v->fat_count; copy++)
            if (!write_sector(v, v->fat_start + copy * v->fat_sectors + s, (uint8_t *)v->fat + s * SECTOR_SIZE))
                return false;
        v->fat_dirty[s / 8] &= ~(1 << (s % 8));
    }
    return arch_disk_flush(v->disk);
}

/* Writes the directory sector that holds entry index, then flushes the disk. */
static bool write_entry(const struct volume *v, int index)
{
    uint32_t sector = (uint32_t)index * sizeof(struct dirent) / SECTOR_SIZE;
    return write_sector(v, v->root_start + sector, (const uint8_t *)v->root + sector * SECTOR_SIZE) &&
           arch_disk_flush(v->disk);
}

static void free_chain(struct volume *v, uint32_t cluster)
{
    for (uint32_t n = 0; valid_cluster(v, cluster) && n < v->cluster_count; n++) {
        uint32_t next = v->fat[cluster];
        set_fat(v, cluster, FAT_FREE);
        cluster = next;
    }
}

/* Next free cluster after "after"; 0 if the volume is full. */
static uint32_t find_free_cluster(const struct volume *v, uint32_t after)
{
    for (uint32_t c = after + 1; c < FIRST_CLUSTER + v->cluster_count; c++)
        if (v->fat[c] == FAT_FREE)
            return c;
    return 0;
}

/* Steps 1 and 2: writes data into free clusters and links them in the FAT (in memory).
 * Returns the first cluster (0 for an empty file); *error is set on failure. */
static uint32_t write_new_chain(struct volume *v, const uint8_t *data, size_t size, const char **error)
{
    uint8_t sector[SECTOR_SIZE];
    uint32_t first = 0, previous = 0, cluster = FIRST_CLUSTER - 1;
    size_t done = 0;
    while (done < size) {
        cluster = find_free_cluster(v, cluster);
        if (!cluster) {
            *error = "disk full";
            break;
        }
        for (uint32_t s = 0; s < v->sectors_per_cluster; s++, done += SECTOR_SIZE) {
            size_t part = done < size ? (size - done < SECTOR_SIZE ? size - done : SECTOR_SIZE) : 0;
            memset(sector, 0, sizeof(sector));
            memcpy(sector, data + done, part);
            if (!write_sector(v, cluster_sector(v, cluster) + s, sector))
                *error = "disk write error";
        }
        set_fat(v, cluster, FAT_END);           /* Reserve it so the next search skips it */
        if (previous)
            set_fat(v, previous, (uint16_t)cluster);
        else
            first = cluster;
        previous = cluster;
        if (*error)
            break;
    }
    if (*error && first) {                      /* Undo the reservation in memory */
        free_chain(v, first);
        return 0;
    }
    return first;
}

static int free_entry(const struct volume *v)
{
    for (uint32_t i = 0; i < v->root_entries; i++)
        if (v->root[i].name[0] == ENTRY_END || v->root[i].name[0] == ENTRY_DELETED)
            return (int)i;
    return -1;
}

static const char *write_locked(struct volume *v, const uint8_t short_name[11], const uint8_t *data,
                                size_t size)
{
    int index = find(v, short_name);
    if (index < 0 && (index = free_entry(v)) < 0)
        return "root directory full";

    const char *error = NULL;
    uint32_t first = write_new_chain(v, data, size, &error);
    if (error || !arch_disk_flush(v->disk) || !write_fat(v))            /* 1 + 2 */
        return error ? error : "disk write error";

    struct dirent *e = &v->root[index];
    bool existed = is_file(e);
    uint32_t old_chain = existed ? e->cluster : 0;
    if (!existed) {
        memset(e, 0, sizeof(*e));
        memcpy(e->name, short_name, 11);
        e->attr = ATTR_ARCHIVE;
        e->create_date = FAT_DATE_2026_01_01;
    }
    e->cluster = (uint16_t)first;
    e->size = (uint32_t)size;
    e->write_date = e->access_date = FAT_DATE_2026_01_01;
    if (!write_entry(v, index))                                         /* 3 */
        return "disk write error";
    free_chain(v, old_chain);                                           /* 4 */
    return write_fat(v) ? NULL : "disk write error";
}

const char *fs_write(const char *name, const void *data, size_t size)
{
    struct volume *v = &volumes[USER];
    uint8_t short_name[11];
    if (!v->mounted)
        return "no user disk";
    if (!to_short_name(name, short_name))
        return "invalid name (use 8.3: up to 8 letters, digits, _ or -, optional .ext)";
    uint64_t irq = arch_irq_save();
    const char *error = write_locked(v, short_name, data, size);
    arch_irq_restore(irq);
    return error;
}

const char *fs_delete(const char *name)
{
    struct volume *v = &volumes[USER];
    uint8_t short_name[11];
    const char *error = NULL;
    uint64_t irq = arch_irq_save();
    int index = v->mounted && to_short_name(name, short_name) ? find(v, short_name) : -1;
    if (index < 0) {
        struct volume *where;
        error = locate(name, &where) ? "system files are read-only" : "no such file";
    } else {
        uint32_t chain = v->root[index].cluster;
        /* Also erase the long-name pieces stored just before the entry (if a host tool made any). */
        for (int i = index; i >= 0 && (i == index || v->root[i].attr == ATTR_LONG_NAME); i--) {
            v->root[i].name[0] = ENTRY_DELETED;
            if (!write_entry(v, i))
                error = "disk write error";
        }
        free_chain(v, chain);                   /* Entry first: a crash leaks, never corrupts */
        if (!write_fat(v))
            error = "disk write error";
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
        uint32_t free_clusters = 0;
        for (uint32_t c = FIRST_CLUSTER; c < FIRST_CLUSTER + v->cluster_count; c++)
            free_clusters += v->fat[c] == FAT_FREE;
        kprintf("%s (%s, %u KiB free):\n", v->name, v->writable ? "writable" : "read-only",
                free_clusters * v->sectors_per_cluster * SECTOR_SIZE / 1024);
        for (uint32_t e = 0; e < v->root_entries && v->root[e].name[0] != ENTRY_END; e++) {
            if (!is_file(&v->root[e]))
                continue;
            char name[13];
            from_short_name(v->root[e].name, name);
            kprintf("  %-14s %7u bytes\n", name, v->root[e].size);
        }
    }
    arch_irq_restore(irq);
}
