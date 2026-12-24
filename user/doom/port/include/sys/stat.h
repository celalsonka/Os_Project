/* sys/stat.h — Directories: the file system has only its root directory (port/libc.c). */
#ifndef SYS_STAT_H
#define SYS_STAT_H

int mkdir(const char *path, int mode);  /* Always fails */

#endif
