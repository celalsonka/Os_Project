/*
 * bigprog.c — A program larger than the old 8 MiB limit that reads a file piece by piece:
 * what DOOM needs (about 12 MiB of memory and a 4 MiB data file read from any position).
 * It reads the compiler "cc" whole, then again in pieces with file_read_at, and compares.
 */
#include "ulib.h"

#define MEMORY   (12 * 1024 * 1024)
#define PIECE    1000           /* Not a multiple of the 512-byte sector: pieces start mid-sector */
#define FILE     "cc"
#define MAX_FILE (256 * 1024)   /* file_read moves at most 256 KiB */

static uint8_t memory[MEMORY];  /* .bss: makes the program 12 MiB without growing the file */

static void fail(const char *why)
{
    print("bigprog: ");
    print(why);
    print("\n");
    exit(1);
}

int main(const char *arg)
{
    (void)arg;
    uint8_t *whole = memory, *pieces = memory + MEMORY - MAX_FILE;     /* At both ends */
    long size = file_size(FILE);
    if (size <= 0 || size > MAX_FILE || file_read(FILE, whole, size) != size)
        fail("cannot read " FILE);
    for (long done = 0; done < size; done += PIECE) {
        long want = size - done < PIECE ? size - done : PIECE;
        if (file_read_at(FILE, pieces + done, want, done) != want)
            fail("file_read_at returned the wrong length");
    }
    if (file_read_at(FILE, pieces, PIECE, size) != 0)
        fail("reading at the end of the file did not return 0");
    for (long i = 0; i < size; i++)
        if (whole[i] != pieces[i])
            fail("the pieces differ from the whole file");
    print("bigprog: 12 MiB program; read " FILE " (");
    print_number(size);
    print(" bytes) in 1000-byte pieces: same as whole\n");
    return 0;
}
