/*
 * fs.h — The file system: two FAT16 volumes.
 *
 *   "system" : on the boot disk (from sector FS_LBA), read-only — programs, libc.c, readme
 *   "user"   : the second disk, writable — the user's files, persistent
 * Only the root directory and 8.3 names ("hello.c") are supported. Files are read and
 * written whole. A name is looked up on the user volume first, then on the system volume.
 */
#ifndef FS_H
#define FS_H

#include <stddef.h>

/* Mounts the volumes and prints their state. */
void fs_init(void);

/* Size of a file, or -1 if it does not exist. */
long fs_size(const char *name);

/* Reads at most max bytes; returns the number of bytes read, or -1. */
long fs_read(const char *name, void *buf, size_t max);

/* Creates or replaces a file on the user volume. Returns NULL on success, otherwise a
 * description of the error. */
const char *fs_write(const char *name, const void *data, size_t size);
const char *fs_delete(const char *name);

void fs_list(void);

#endif
