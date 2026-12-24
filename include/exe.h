/*
 * exe.h — The executable file format of this OS.
 *
 * An executable is a flat image linked to run at USER_SPACE_BASE (512 GiB), preceded by a
 * 16-byte header. The header says how much memory the program needs in total, so that the
 * zero-initialised data (.bss) does not have to be stored in the file:
 *
 *   offset 0   magic        "EXE1"
 *   offset 4   reserved     0
 *   offset 8   memory_size  bytes from the start of the image to the end of .bss
 *   offset 16  entry point  (execution starts here)
 *
 * Producers: user/user.ld (programs built with the host gcc) and user/cc.c (programs built
 * inside the OS). Consumer: kernel/process.c. Like a.out, but smaller.
 */
#ifndef EXE_H
#define EXE_H

#include <stdint.h>

#define EXE_MAGIC        0x31455845u            /* "EXE1" in little-endian */
#define EXE_HEADER_SIZE  16
#define EXE_MEMORY_MAX   (32 * 1024 * 1024)     /* Largest program the kernel will load (DOOM: ~12 MiB) */

struct exe_header {
    uint32_t magic;
    uint32_t reserved;
    uint64_t memory_size;
};

_Static_assert(sizeof(struct exe_header) == EXE_HEADER_SIZE, "header is 16 bytes");

#endif
