/*
 * duzenle.c — Satır tabanlı metin editörü: "duzenle <dosya>".
 *
 * Dosya bütün olarak okunur, satırlara bölünür, düzenlenir ve bütün olarak yazılır
 * (file_read / file_write). Satırlar sabit boyutlu bir dizide durur: programlarda heap
 * yok, ekleme/silme satırları kaydırmaktır (memmove). Fikir: Unix'in "ed" editörü.
 *
 *   l        listele              e [n]  n. satırdan önce ekle (yoksa sona); "." bitirir
 *   d <n>    n. satırı değiştir    s <n>  n. satırı sil
 *   k        kaydet               c      çık  (c! kaydetmeden çık)      y  yardım
 */
#include "ulib.h"

#define MAX_LINES 200
#define LINE_LEN  120

static char lines[MAX_LINES][LINE_LEN];
static int line_count;
static bool modified;
static char file[MAX_LINES * LINE_LEN];

static void load(const char *name)
{
    long size = file_read(name, file, sizeof(file) - 1);
    if (FAILED(size)) {
        print("Yeni dosya: ");
        print(name);
        print("\n");
        return;
    }
    int column = 0;
    for (long i = 0; i < size && line_count < MAX_LINES; i++) {
        if (file[i] == '\n') {
            line_count++;
            column = 0;
        } else if (column < LINE_LEN - 1) {     /* Uzun satır kesilir */
            lines[line_count][column++] = file[i];
        }
    }
    if (column > 0 && line_count < MAX_LINES)   /* Son satırın sonunda '\n' yoksa */
        line_count++;
    print_number(line_count);
    print(" satır okundu\n");
}

static void save(const char *name)
{
    size_t size = 0;
    for (int i = 0; i < line_count; i++) {
        size_t len = strlen(lines[i]);
        memcpy(file + size, lines[i], len);
        size += len;
        file[size++] = '\n';
    }
    if (FAILED(file_write(name, file, size))) {
        print("Kaydedilemedi (disk dolu ya da kullanıcı diski yok)\n");
        return;
    }
    modified = false;
    print("Kaydedildi: ");
    print_number((long)size);
    print(" bayt\n");
}

static void list(void)
{
    for (int i = 0; i < line_count; i++) {
        print_number(i + 1);
        print(i + 1 < 10 ? "  | " : " | ");
        print(lines[i]);
        print("\n");
    }
}

/* "." yazılana kadar okunan satırları at'tan önceye ekler. */
static void insert(int at)
{
    char line[LINE_LEN];
    print("(bitirmek için tek başına . yazın)\n");
    for (;;) {
        read_line(line, sizeof(line));
        if (strcmp(line, ".") == 0)
            return;
        if (line_count == MAX_LINES) {
            print("Satır sınırı doldu\n");
            return;
        }
        memmove(lines[at + 1], lines[at], (size_t)(line_count - at) * LINE_LEN);
        memcpy(lines[at], line, LINE_LEN);
        line_count++;
        at++;
        modified = true;
    }
}

/* "x 12" biçimindeki komutun sayısını okur; geçerli satır no değilse -1. */
static int line_number(const char *s, int max)
{
    long n;
    while (*s == ' ')
        s++;
    return parse_number(s, &n) && n >= 1 && n <= max ? (int)n - 1 : -1;
}

int main(const char *arg)
{
    char command[LINE_LEN];
    if (arg[0] == '\0') {
        print("Kullanım: duzenle <dosya>\n");
        return 1;
    }
    load(arg);
    print("Komutlar için y yazın.\n");
    for (;;) {
        print("duzenle> ");
        read_line(command, sizeof(command));
        char c = command[0];
        const char *rest = command + 1;
        if (c == 'l' && !*rest) {
            list();
        } else if (c == 'e') {
            int at = *rest ? line_number(rest, line_count + 1) : line_count;
            if (at < 0)
                print("Geçersiz satır numarası\n");
            else
                insert(at);
        } else if (c == 'd' || c == 's') {
            int n = line_number(rest, line_count);
            if (n < 0) {
                print("Geçersiz satır numarası\n");
            } else if (c == 's') {
                memmove(lines[n], lines[n + 1], (size_t)(line_count - n - 1) * LINE_LEN);
                line_count--;
                modified = true;
            } else {
                print("Eski: ");
                print(lines[n]);
                print("\nYeni: ");
                read_line(lines[n], LINE_LEN);
                modified = true;
            }
        } else if (c == 'k' && !*rest) {
            save(arg);
        } else if (c == 'c' && (!*rest || strcmp(rest, "!") == 0)) {
            if (!modified || *rest)
                return 0;
            print("Kaydedilmemiş değişiklik var: kaydetmek için k, atmak için c!\n");
        } else if (c == 'y' || c) {
            print("l listele | e [n] ekle | d <n> değiştir | s <n> sil | k kaydet | c çık\n");
        }
    }
}
