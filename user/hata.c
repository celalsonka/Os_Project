/*
 * hata.c — Bellek korumasını gösterir: program çekirdek belleğine yazmaya çalışır.
 * Sayfa U=0 olduğu için işlemci sayfa hatası verir; çekirdek yalnızca bu programı
 * sonlandırır, sistem çalışmaya devam eder.
 */
#include "ulib.h"

#define KERNEL_ADDRESS 0x100000         /* Çekirdeğin kodu */

int main(const char *arg)
{
    (void)arg;
    print("hata: çekirdek belleğine yazmayı deniyorum...\n");
    *(volatile long *)KERNEL_ADDRESS = 0;
    print("hata: bu satır hiç yazılmamalı!\n");
    return 1;
}
