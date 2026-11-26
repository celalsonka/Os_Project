/*
 * sonsuz.c — Hiç sistem çağrısı yapmayan sonsuz döngü. Zamanlayıcı kesmesi işlemciyi
 * yine de geri aldığı için sistem donmaz (kesintili çok görevlilik); "durdur" ile biter.
 */
#include "ulib.h"

int main(void)
{
    print("sonsuz: döngüye giriyorum\n");
    for (;;)
        __asm__ volatile("" ::: "memory");      /* Derleyici döngüyü silmesin */
}
