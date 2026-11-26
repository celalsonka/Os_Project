/*
 * spin.c — An endless loop that never makes a system call. The timer interrupt still takes
 * the CPU back, so the system does not freeze (preemptive multitasking). Ctrl+C or "kill"
 * ends it.
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    print("spin: entering an endless loop\n");
    for (;;)
        __asm__ volatile("" ::: "memory");      /* Keep the compiler from removing the loop */
}
