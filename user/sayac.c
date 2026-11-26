/*
 * sayac.c — Uyuyarak sayan program: arka planda (&) çalıştırılınca komut satırı ile
 * aynı anda ilerlediği görülür (çok görevlilik).
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    for (int i = 1; i <= 5; i++) {
        print("sayac: ");
        print_number(i);
        print(" (");
        print_number(uptime());
        print(" ms)\n");
        sleep(500);
    }
    return 0;
}
