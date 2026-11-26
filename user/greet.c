/*
 * greet.c — Keyboard input: asks for your name and greets you.
 * read_line blocks in the kernel: while waiting for a key the program uses no CPU time.
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    char name[64];
    print("What is your name? ");
    read_line(name, sizeof(name));
    print("Hello, ");
    print(name[0] ? name : "stranger");
    print("!\n");
    return 0;
}
