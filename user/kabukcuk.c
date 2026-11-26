/*
 * kabukcuk.c — Kullanıcı modunda küçük bir kabuk: program başlatan program.
 * Okunan satırın ilk sözcüğü program adı, kalanı argümanıdır; spawn ile başlatılır,
 * wait ile bitmesi beklenir (bu sürede klavye çocuğa geçer, Ctrl+C onu durdurur).
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    char line[128];
    print("kabukcuk: program adı yazın, çıkmak için 'cik'\n");
    for (;;) {
        print("kabukcuk> ");
        read_line(line, sizeof(line));
        if (strcmp(line, "cik") == 0)
            return 0;
        if (line[0] == '\0')
            continue;

        char *rest = line;                      /* Satırı ad ve argümana böl */
        while (*rest && *rest != ' ')
            rest++;
        if (*rest)
            *rest++ = '\0';

        long id = spawn(line, rest);
        if (FAILED(id)) {
            print("başlatılamadı: ");
            print(line);
            print("\n");
            continue;
        }
        long code = wait(id);
        print("(çıkış kodu ");
        print_number(code);
        print(")\n");
    }
}
