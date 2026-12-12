/*
 * syscall.h — The contract between user programs and the kernel.
 *
 * A program calls the kernel with "int 0x80" (x86_64: number in RAX, arguments in RDI, RSI,
 * RDX, result in RAX) or "svc #0" (aarch64: number in x8, arguments in x0-x2, result in x0);
 * SYS_ERROR means failure.
 * Programs are written in C and compiled either by the host gcc (user/, see ulib.h)
 * or by the OS compiler (cc, see fs/system/libc.c); both use these numbers.
 */
#ifndef SYSCALL_H
#define SYSCALL_H

enum syscall_number {
    SYS_EXIT,           /* exit(code)                    : end the program (code 0-255) */
    SYS_WRITE,          /* write(text, length)           : write to the console */
    SYS_SLEEP,          /* sleep(ms) */
    SYS_UPTIME,         /* uptime()                      : milliseconds since boot */
    SYS_GETPID,         /* getpid()                      : task number */
    SYS_READ,           /* read(buffer, size)            : one line from the keyboard, its length */
    SYS_SPAWN,          /* spawn(name, argument)         : start a program, returns its task number */
    SYS_WAIT,           /* wait(id)                      : wait for a child, returns its exit code */
    SYS_FILE_READ,      /* file_read(name, buffer, size) : read a whole file, bytes read */
    SYS_FILE_WRITE,     /* file_write(name, data, size)  : create or replace a file, 0 */
    SYS_FILE_DELETE,    /* file_delete(name)             : 0 */
};

#define SYS_ERROR ((unsigned long)-1)

#endif
