/*
 * shell.c — Basit komut satırı.
 *
 * Döngü: istem yaz -> klavyeden bir satır oku (yazılanı ekrana yansıt, Backspace ile sil)
 * -> ilk sözcüğü komut, kalanını argüman say -> komut tablosundan bulup çalıştır.
 * Satır UTF-8 olarak saklanır; Türkçe harfler 2 bayt olduğundan silme işlemi
 * bayt değil karakter siler.
 */
#include "shell.h"

#include "arch.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "kprintf.h"
#include "memmap.h"
#include "string.h"
#include "utf8.h"

#define LINE_MAX 160

static const struct boot_info *boot_info;

static void cmd_help(const char *arg);
static void cmd_clear(const char *arg) { (void)arg; fbcon_clear(); }
static void cmd_echo(const char *arg) { kprintf("%s\n", arg); }
static void cmd_memory(const char *arg) { (void)arg; memmap_print(boot_info); }

static void cmd_screen(const char *arg)
{
    (void)arg;
    const struct framebuffer_info *fb = fb_info();
    const struct font *f = font_current();
    kprintf("Ekran: %ux%u, %u bit/piksel, satır %u bayt, adres 0x%llx\n",
            fb->width, fb->height, fb->bpp, fb->pitch, (unsigned long long)fb->base);
    kprintf("Font : %s (%ux%u piksel), konsol %ux%u karakter\n",
            f->name, f->width, f->height, fbcon_cols(), fbcon_rows());
}

static void cmd_font(const char *arg)
{
    if (*arg == '\0') {
        kprintf("Fontlar:");
        for (size_t i = 0; font_name(i); i++) {
            bool active = strcmp(font_name(i), font_current()->name) == 0;
            kprintf(" %s%s", font_name(i), active ? "*" : "");
        }
        kprintf("\nKullanım: font <ad>\n");
        return;
    }
    if (!font_select(arg)) {
        kprintf("Bilinmeyen font: %s\n", arg);
        return;
    }
    fbcon_init();                       /* Hücre boyutu değişti: ızgarayı yeniden kur */
    cmd_screen("");
}

static const struct command {
    const char *name;
    const char *help;
    void (*run)(const char *arg);
} commands[] = {
    { "yardim",  "komutları listele",               cmd_help },
    { "temizle", "ekranı temizle",                  cmd_clear },
    { "yaz",     "yaz <metin>: metni geri yaz",     cmd_echo },
    { "bellek",  "fiziksel bellek haritası",        cmd_memory },
    { "ekran",   "ekran ve font bilgisi",           cmd_screen },
    { "font",    "font [ad]: fontları listele/değiştir", cmd_font },
};
#define COMMAND_COUNT (sizeof(commands) / sizeof(commands[0]))

static void cmd_help(const char *arg)
{
    (void)arg;
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        kprintf("  %-8s %s\n", commands[i].name, commands[i].help);
}

/* Satırı ilk boşlukta komut ve argümana böler, komutu çalıştırır. */
static void execute(char *line)
{
    while (*line == ' ')
        line++;
    if (*line == '\0')
        return;
    char *arg = line;
    while (*arg && *arg != ' ')
        arg++;
    if (*arg)
        *arg++ = '\0';
    while (*arg == ' ')
        arg++;

    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(commands[i].name, line) == 0) {
            commands[i].run(arg);
            return;
        }
    }
    kprintf("Bilinmeyen komut: %s ('yardim' yazın)\n", line);
}

/* Enter'a kadar bir satır okur; yazılanları ekrana yansıtır. */
static void read_line(char *line)
{
    size_t len = 0;
    for (;;) {
        fbcon_cursor(true);
        uint32_t c = arch_keyboard_read();
        fbcon_cursor(false);

        if (c == '\n') {
            kprintf("\n");
            line[len] = '\0';
            return;
        }
        if (c == '\b') {
            if (len == 0)
                continue;
            do                          /* UTF-8 devam baytlarını (10xxxxxx) da sil */
                len--;
            while (len > 0 && ((uint8_t)line[len] & 0xC0) == 0x80);
            kprintf("\b \b");           /* Geri git, boşlukla ez, yine geri git */
            continue;
        }
        if (c < 0x20)                   /* Tab ve diğer kontrol karakterleri yok */
            continue;
        char bytes[5];
        int n = utf8_encode(c, bytes);
        if (len + n >= LINE_MAX)
            continue;
        bytes[n] = '\0';
        memcpy(line + len, bytes, n);
        len += n;
        kprintf("%s", bytes);
    }
}

void shell_run(const struct boot_info *bi)
{
    boot_info = bi;
    char line[LINE_MAX];
    kprintf("Komutlar için 'yardim' yazın.\n");
    for (;;) {
        fbcon_set_color(COLOR_LIGHT_GREEN, COLOR_BLACK);
        kprintf("> ");
        fbcon_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
        read_line(line);
        execute(line);
    }
}
