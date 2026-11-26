/*
 * crash.c — Shows memory protection: the program tries to write to kernel memory.
 * The page has U=0, so the CPU raises a page fault; the kernel ends only this program and
 * the system keeps running.
 */
#include "ulib.h"

#define KERNEL_ADDRESS 0x100000         /* The kernel's code */

int main(const char *arg)
{
    (void)arg;
    print("crash: trying to write to kernel memory...\n");
    *(volatile long *)KERNEL_ADDRESS = 0;
    print("crash: this line must never be printed!\n");
    return 1;
}
