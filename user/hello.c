/*
 * hello.c — The smallest user program: writes from ring 3 through a system call.
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    print("Hello! I am a program running in user mode, my task number is ");
    print_number(getpid());
    print(".\n");
    return 0;
}
