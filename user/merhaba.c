/*
 * merhaba.c — En küçük kullanıcı programı: halka 3'ten sistem çağrısıyla yazar.
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    print("Merhaba! Ben kullanıcı modunda çalışan bir programım, görev numaram ");
    print_number(getpid());
    print(".\n");
    return 0;
}
