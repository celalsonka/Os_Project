/*
 * merhaba.c — En küçük kullanıcı programı: halka 3'ten sistem çağrısıyla yazar.
 */
#include "ulib.h"

int main(void)
{
    print("Merhaba! Ben kullanıcı modunda çalışan bir programım, görev numaram ");
    print_number(getpid());
    print(".\n");
    return 0;
}
