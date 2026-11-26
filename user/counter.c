/*
 * counter.c — Counts while sleeping between steps. Run it in the background ("counter &")
 * and the shell keeps working at the same time (multitasking).
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    for (int i = 1; i <= 5; i++) {
        print("counter: ");
        print_number(i);
        print(" (");
        print_number(uptime());
        print(" ms)\n");
        sleep(500);
    }
    return 0;
}
