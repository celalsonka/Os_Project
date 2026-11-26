/*
 * shell.c — Basit komut satırı (çekirdeğin ilk görevi "kabuk" olarak çalışır).
 *
 * Döngü: istem yaz -> bir satır oku (tty) -> ilk sözcüğü komut, kalanını argüman say ->
 * yerleşik komutsa çalıştır, değilse aynı adlı programı başlat (Unix kabukları gibi).
 * Program ön planda çalışırken klavye ona geçer; Ctrl+C onu durdurur. Sonuna "&" konan
 * program arka planda çalışır ve komut satırı hemen geri döner.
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
#include "tty.h"

#define LINE_MAX 160

static const struct boot_info *boot_info;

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
/* Metni yazar; "yaz metin > dosya" metni dosyaya kaydeder. */
static void cmd_echo(const char *arg)
{
    char text[LINE_MAX];
    const char *redirect = NULL;
    for (const char *p = arg; *p; p++)
        if (p[0] == ' ' && p[1] == '>' && p[2] == ' ')
            redirect = p;
    if (!redirect) {
        kprintf("%s\n", arg);
        return;
    }
    size_t len = (size_t)(redirect - arg);
    memcpy(text, arg, len);
    text[len++] = '\n';
    const char *error = fs_write(redirect + 3, text, len);
    if (error)
        kprintf("Yazılamadı: %s\n", error);
}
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
    fs_list();
}

/* Dosyanın tamamını heap'e okur ('\0' ile sonlandırır); bulunamazsa NULL. */
static char *load_file(const char *name, long *size)
{
    *size = fs_size(name);
    char *data = *size >= 0 ? kmalloc((size_t)*size + 1) : NULL;
    if (data && fs_read(name, data, (size_t)*size) == *size) {
        data[*size] = '\0';
        return data;
    }
    kfree(data);
    kprintf("Dosya okunamadı: %s\n", name);
    return NULL;
}

static void cmd_read(const char *arg)
{
    long size;
    char *text = load_file(arg, &size);
    if (text)
        kprintf("%s", text);
    kfree(text);
}

static void cmd_delete(const char *arg)
{
    const char *error = fs_delete(arg);
    if (error)
        kprintf("Silinemedi: %s\n", error);
}

static void cmd_copy(const char *arg)
{
    char source[64];
    const char *target = arg;
    while (*target && *target != ' ')
        target++;
    size_t len = (size_t)(target - arg);
    while (*target == ' ')
        target++;
    if (len == 0 || len >= sizeof(source) || *target == '\0') {
        kprintf("Kullanım: kopyala <kaynak> <hedef>\n");
        return;
    }
    memcpy(source, arg, len);
    source[len] = '\0';
    long size;
    char *data = load_file(source, &size);
    const char *error = data ? fs_write(target, data, (size_t)size) : NULL;
    if (error)
        kprintf("Kopyalanamadı: %s\n", error);
    kfree(data);
}

/* "ad [argüman] [&]": programı ön planda çalıştırıp bekler ya da arka planda başlatır. */
static void run_program(const char *name, char *arg)
{
    size_t len = strlen(arg);
    bool background = len > 0 && arg[len - 1] == '&';
    if (background) {
        arg[--len] = '\0';
        while (len > 0 && arg[len - 1] == ' ')
            arg[--len] = '\0';
    }
    int id = process_spawn(name, arg, !background);
    if (id < 0) {
        kprintf("Bilinmeyen komut ya da program: %s ('yardim' yazın)\n", name);
        return;
    }
    if (background) {
        kprintf("[%d] %s arka planda\n", id, name);
        return;
    }
    int code;
    if (process_wait(id, &code) && code != 0)
        kprintf("[%s] çıkış kodu %d\n", name, code);
}

static void cmd_run(const char *arg)
{
    char line[LINE_MAX];
    ksnprintf(line, sizeof(line), "%s", arg);
    char *rest = line;
    while (*rest && *rest != ' ')
        rest++;
    if (*rest)
        *rest++ = '\0';
    if (line[0])
        run_program(line, rest);
    else
        kprintf("Kullanım: calistir <program> [argüman] [&]\n");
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
    { "sil",      "sil <dosya>: kullanıcı dosyasını sil",    cmd_delete },
    { "kopyala",  "kopyala <kaynak> <hedef>",                cmd_copy },
    { "calistir", "calistir <program> [argüman] [&]",        cmd_run },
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
    run_program(line, arg);             /* Yerleşik değil: aynı adlı program */
}

void shell_run(const struct boot_info *bi)
{
    boot_info = bi;
    char line[LINE_MAX];
    kprintf("Komutlar için 'yardim' yazın; programlar adlarıyla çalışır (ör. merhaba, topla.tr).\n");
    for (;;) {
        fbcon_set_color(COLOR_LIGHT_GREEN, COLOR_BLACK);
        kprintf("> ");
        fbcon_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
        tty_read_line(line, sizeof(line));
        execute(line);
    }
}
