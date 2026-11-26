/*
 * shell.c — Basit komut satırı (çekirdeğin ilk görevi "kabuk" olarak çalışır).
 *
 * Döngü: istem yaz -> klavyeden bir satır oku (yazılanı ekrana yansıt, Backspace ile sil)
 * -> ilk sözcüğü komut, kalanını argüman say -> komut tablosundan bulup çalıştır.
 * Tuş beklerken işlemci "hlt" ile uyur; klavye ya da zamanlayıcı kesmesi uyandırır.
 * Satır UTF-8 saklanır; Türkçe harfler 2 bayt olduğundan silme bayt değil karakter siler.
 */
#include "shell.h"

#include "arch.h"
#include "fb.h"
#include "fbcon.h"
#include "font.h"
#include "fs.h"
#include "heap.h"
#include "kprintf.h"
#include "memmap.h"
#include "pmm.h"
#include "process.h"
#include "string.h"
#include "task.h"
#include "utf8.h"

#define LINE_MAX 160
#define KEY_ESC  0x1B

static const struct boot_info *boot_info;

static uint32_t read_key(void)
{
    uint32_t c;
    while (!arch_keyboard_poll(&c))
        arch_wait_for_interrupt();
    return c;
}

/* Ondalık sayıyı okur; sayı değilse -1. */
static int parse_number(const char *s)
{
    int n = 0;
    if (*s == '\0')
        return -1;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return -1;
        n = n * 10 + (*s - '0');
    }
    return n;
}

static void cmd_help(const char *arg);
static void cmd_clear(const char *arg) { (void)arg; fbcon_clear(); }
static void cmd_echo(const char *arg) { kprintf("%s\n", arg); }
static void cmd_tasks(const char *arg) { (void)arg; task_print_all(); }

static void cmd_memory(const char *arg)
{
    (void)arg;
    memmap_print(boot_info);
    kprintf("Boş fiziksel bellek: %lu KiB, heap'te boş: %zu KiB\n",
            pmm_free_pages() * PAGE_SIZE / 1024, heap_free_bytes() / 1024);
}

static void cmd_screen(const char *arg)
{
    (void)arg;
    const struct framebuffer_info *fb = fb_info();
    const struct font *f = font_current();
    kprintf("Ekran: %ux%u, %u bit/piksel, satır %u bayt, adres 0x%lx\n",
            fb->width, fb->height, fb->bpp, fb->pitch, fb->base);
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

static void cmd_time(const char *arg)
{
    (void)arg;
    uint64_t ms = uptime_ms();
    kprintf("Açılıştan beri %lu.%03lu saniye\n", ms / 1000, ms % 1000);
}

static void cmd_files(const char *arg)
{
    (void)arg;
    const struct file *f;
    for (size_t i = 0; (f = fs_file(i)); i++)
        kprintf("  %-16s %6u bayt\n", f->name, f->size);
}

static void cmd_read(const char *arg)
{
    const struct file *f = fs_find(arg);
    char *text = f ? fs_read(f) : NULL;
    if (!text) {
        kprintf("Dosya okunamadı: %s\n", arg);
        return;
    }
    kprintf("%s", text);
    kfree(text);
}

/* "calistir ad" programı ön planda çalıştırır (bitene kadar bekler, Esc durdurur);
 * "calistir ad &" arka planda başlatıp hemen döner. */
static void cmd_run(const char *arg)
{
    char name[100];
    size_t len = strlen(arg);
    bool background = len > 0 && arg[len - 1] == '&';
    if (background)
        len--;
    while (len > 0 && arg[len - 1] == ' ')
        len--;
    if (len == 0 || len >= sizeof(name)) {
        kprintf("Kullanım: calistir <dosya> [&]\n");
        return;
    }
    memcpy(name, arg, len);
    name[len] = '\0';

    const struct file *f = fs_find(name);
    void *image = f ? fs_read(f) : NULL;
    int id = image ? process_start(name, image, f->size) : -1;
    kfree(image);                       /* Program kendi sayfalarına kopyalandı */
    if (id < 0) {
        kprintf("Çalıştırılamadı: %s\n", name);
        return;
    }
    if (background) {
        kprintf("[%d] %s arka planda\n", id, name);
        return;
    }
    while (task_alive(id)) {
        uint32_t c;
        if (arch_keyboard_poll(&c) && c == KEY_ESC && task_kill(id))
            kprintf("[%d] %s durduruldu (Esc)\n", id, name);
        arch_wait_for_interrupt();
    }
}

static void cmd_kill(const char *arg)
{
    int id = parse_number(arg);
    if (id >= 0 && task_kill(id))
        kprintf("Görev %d durduruldu\n", id);
    else
        kprintf("Durdurulamadı: '%s' (yalnızca kullanıcı programları)\n", arg);
}

/* İstisna işleyicisini göstermek için çekirdekte kasıtlı sıfıra bölme: sistem durur. */
static void cmd_exception(const char *arg)
{
    (void)arg;
    /* İkisi de volatile: gcc "1 / x" gibi bölmeleri karşılaştırmaya çevirebiliyor;
     * böylece gerçek bir bölme komutu (idiv) çalışır. */
    volatile int dividend = 100, zero = 0;
    kprintf("%d\n", dividend / zero);
}

static const struct command {
    const char *name;
    const char *help;
    void (*run)(const char *arg);
} commands[] = {
    { "yardim",   "komutları listele",                       cmd_help },
    { "temizle",  "ekranı temizle",                          cmd_clear },
    { "yaz",      "yaz <metin>: metni geri yaz",             cmd_echo },
    { "bellek",   "bellek haritası, boş bellek",             cmd_memory },
    { "ekran",    "ekran ve font bilgisi",                   cmd_screen },
    { "font",     "font [ad]: fontları listele/değiştir",    cmd_font },
    { "zaman",    "açılıştan beri geçen süre",               cmd_time },
    { "dosyalar", "diskteki dosyalar",                       cmd_files },
    { "oku",      "oku <dosya>: dosyayı yazdır",             cmd_read },
    { "calistir", "calistir <dosya> [&]: program çalıştır",  cmd_run },
    { "gorevler", "çalışan görevler",                        cmd_tasks },
    { "durdur",   "durdur <no>: programı durdur",            cmd_kill },
    { "istisna",  "çekirdekte sıfıra böl (sistem durur)",    cmd_exception },
};
#define COMMAND_COUNT (sizeof(commands) / sizeof(commands[0]))

static void cmd_help(const char *arg)
{
    (void)arg;
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        kprintf("  %-9s %s\n", commands[i].name, commands[i].help);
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
        uint32_t c = read_key();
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
        if (c < 0x20)                   /* Tab, Esc ve diğer kontrol karakterleri yok */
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
