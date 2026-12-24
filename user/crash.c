/*
 * crash.c — Shows memory protection: the program tries to write to kernel memory.
 * The page is closed to programs (x86: U=0, aarch64: no EL0 access), so the CPU raises a fault
 * (page fault / data abort); the kernel ends only this program and the system keeps running.
 * First the same through a system call: the kernel must refuse an address that is not the
 * program's own, here one where address + length wraps around past 2^64 to a small number.
 */
#include "ulib.h"

#define KERNEL_ADDRESS 0x100000         /* Kernel memory on both machines */
#define WRAP_ADDRESS   0xFFFFFFFFFFFFFFFFUL     /* + 2 bytes = 1 after wrapping around */

int main(const char *arg)
{
    (void)arg;
    if (FAILED(write((const char *)WRAP_ADDRESS, 2)))
        print("crash: the kernel refused a bad address in a system call\n");
    print("crash: trying to write to kernel memory...\n");
    *(volatile long *)KERNEL_ADDRESS = 0;
    print("crash: this line must never be printed!\n");
    return 1;
}
