/*
 * run.c — Test helper for the build machine (Linux), not part of the OS.
 *
 *   run cc <file.c>      runs the compiler (user/cc.c, built with ulib_host.h)
 *   run exe <program>    runs an executable made by cc, as the OS would
 *
 * To run an executable it is mapped at the address it was linked for (0x8000000000) and its
 * "int 0x80" instructions are replaced by "ud2": each one raises SIGILL, and the signal
 * handler performs the system call (exit, write, sleep, uptime, getpid, read) and resumes
 * after it. Enough to test the compiler's output without booting the OS.
 */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

#define BASE        0x8000000000UL
#define HEADER_SIZE 16
#define UD2         0x0B0F              /* bytes 0F 0B */

int cc_main(const char *arg);

static void syscall_handler(int sig, siginfo_t *info, void *context)
{
    (void)sig;
    (void)info;
    greg_t *r = ((ucontext_t *)context)->uc_mcontext.gregs;
    long number = r[REG_RAX], a = r[REG_RDI], b = r[REG_RSI], result = 0;
    switch (number) {
    case 0:                                         /* exit */
        fflush(stdout);
        _exit((int)a);
    case 1:                                         /* write */
        fwrite((const void *)a, 1, (size_t)b, stdout);
        result = b;
        break;
    case 3:                                         /* uptime: fixed, so output is stable */
        result = 12345;
        break;
    case 4:                                         /* getpid */
        result = 7;
        break;
    case 5: {                                       /* read one line */
        char *buf = (char *)a;
        if (!fgets(buf, (int)b, stdin))
            buf[0] = '\0';
        buf[strcspn(buf, "\n")] = '\0';
        result = (long)strlen(buf);
        break;
    }
    case 2:                                         /* sleep: nothing to wait for */
        break;
    default:
        result = -1;
    }
    r[REG_RAX] = result;
    r[REG_RIP] += 2;                                /* Continue after the ud2 */
}

static int run_executable(const char *path)
{
    static unsigned char image[1 << 20];
    FILE *f = fopen(path, "rb");
    if (!f)
        return perror(path), 99;
    size_t size = fread(image, 1, sizeof(image), f);
    fclose(f);
    unsigned long memory = *(unsigned long *)(image + 8);
    for (size_t i = HEADER_SIZE; i + 1 < size; i++)        /* int 0x80 = CD 80 */
        if (image[i] == 0xCD && image[i + 1] == 0x80)
            *(unsigned short *)(image + i) = UD2;
    void *p = mmap((void *)BASE, (memory + 4095) & ~4095UL, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p != (void *)BASE)
        return perror("mmap"), 99;
    memcpy(p, image, size);
    struct sigaction sa = { .sa_sigaction = syscall_handler, .sa_flags = SA_SIGINFO };
    sigaction(SIGILL, &sa, NULL);
    ((void (*)(const char *))(BASE + HEADER_SIZE))("");    /* Never returns: exit syscall */
    return 98;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "cc") == 0)
        return cc_main(argv[2]);
    if (argc == 3 && strcmp(argv[1], "exe") == 0)
        return run_executable(argv[2]);
    fprintf(stderr, "usage: run cc <file.c> | run exe <program>\n");
    return 1;
}
