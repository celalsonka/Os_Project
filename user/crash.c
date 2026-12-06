/*
 * crash.c — Shows memory protection: the program tries to write to kernel memory.
 * The page is closed to programs (x86: U=0, aarch64: no EL0 access), so the CPU raises a fault
 * (page fault / data abort); the kernel ends only this program and the system keeps running.
 */
#include "ulib.h"

#define KERNEL_ADDRESS 0x100000         /* Kernel memory on both machines */

int main(const char *arg)
{
    (void)arg;
    print("crash: trying to write to kernel memory...\n");
    *(volatile long *)KERNEL_ADDRESS = 0;
    print("crash: this line must never be printed!\n");
    return 1;
}
