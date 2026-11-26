/*
 * selam.c — Klavyeden okuma: program adınızı sorar ve selamlar.
 * read_line çekirdekte bloklanır: tuş gelene kadar program işlemciyi kullanmaz.
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    char name[64];
    print("Adın ne? ");
    read_line(name, sizeof(name));
    print("Merhaba, ");
    print(name[0] ? name : "isimsiz");
    print("!\n");
    return 0;
}
