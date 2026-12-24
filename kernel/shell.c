/*
 * shell.c — The command line (runs as the kernel's first task, "shell").
 *
 * Loop: print a prompt -> read a line (tty) -> the first word is the command, the rest its
 * argument -> run it if it is built in, otherwise start the program of that name (like a
 * Unix shell). While a program runs in the foreground it owns the keyboard and Ctrl+C stops
 * it; a program followed by "&" runs in the background and the prompt returns at once.
 * A name ending in ".c" is compiled and run by the OS's C compiler (see process.c).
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

/* Parses a decimal number; -1 if the text is not one. */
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

/* Splits "first rest..." at the first space: returns rest, first is terminated. */
static char *split_word(char *line)
{
    char *rest = line;
    while (*rest && *rest != ' ')
        rest++;
    if (*rest)
        *rest++ = '\0';
    while (*rest == ' ')
        rest++;
    return rest;
}

static void cmd_help(char *arg);
static void cmd_clear(char *arg) { (void)arg; fbcon_clear(); }
static void cmd_ps(char *arg) { (void)arg; task_print_all(); }
static void cmd_ls(char *arg) { (void)arg; fs_list(); }

/* Prints the text; "echo text > file" writes it to a file instead. */
static void cmd_echo(char *arg)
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
        kprintf("echo: %s\n", error);
}

static void cmd_mem(char *arg)
{
    (void)arg;
    memmap_print(boot_info);
    kprintf("Free physical memory: %lu KiB, free heap: %zu KiB\n",
            pmm_free_pages() * PAGE_SIZE / 1024, heap_free_bytes() / 1024);
}

static void cmd_screen(char *arg)
{
    (void)arg;
    const struct framebuffer_info *fb = fb_info();
    const struct font *f = font_current();
    kprintf("Screen: %ux%u, %u bits/pixel, %u bytes/line, address 0x%lx\n",
            fb->width, fb->height, fb->bpp, fb->pitch, fb->base);
    kprintf("Font  : %s (%ux%u pixels), console %ux%u characters\n",
            f->name, f->width, f->height, fbcon_cols(), fbcon_rows());
}

static void cmd_font(char *arg)
{
    if (*arg == '\0') {
        kprintf("Fonts:");
        for (size_t i = 0; font_name(i); i++) {
            bool active = strcmp(font_name(i), font_current()->name) == 0;
            kprintf(" %s%s", font_name(i), active ? "*" : "");
        }
        kprintf("\nUsage: font <name>\n");
        return;
    }
    if (!font_select(arg)) {
        kprintf("Unknown font: %s\n", arg);
        return;
    }
    fbcon_init();                       /* The cell size changed: rebuild the grid */
    cmd_screen(arg);
}

static void cmd_uptime(char *arg)
{
    (void)arg;
    uint64_t ms = uptime_ms();
    kprintf("Up for %lu.%03lu seconds\n", ms / 1000, ms % 1000);
}

/* Reads a whole file into the heap ('\0' terminated); NULL if it cannot be read. */
static char *load_file(const char *name, long *size)
{
    *size = fs_size(name);
    char *data = *size >= 0 ? kmalloc((size_t)*size + 1) : NULL;
    if (data && fs_read(name, data, 0, (size_t)*size) == *size) {
        data[*size] = '\0';
        return data;
    }
    kfree(data);
    kprintf("Cannot read %s\n", name);
    return NULL;
}

static void cmd_cat(char *arg)
{
    long size;
    char *text = load_file(arg, &size);
    if (text)
        kprintf("%s", text);
    kfree(text);
}

static void cmd_rm(char *arg)
{
    const char *error = fs_delete(arg);
    if (error)
        kprintf("rm: %s\n", error);
}

static void cmd_cp(char *arg)
{
    char *target = split_word(arg);
    if (!arg[0] || !target[0]) {
        kprintf("Usage: cp <source> <target>\n");
        return;
    }
    long size;
    char *data = load_file(arg, &size);
    const char *error = data ? fs_write(target, data, (size_t)size) : NULL;
    if (error)
        kprintf("cp: %s\n", error);
    kfree(data);
}

/* "name [argument] [&]": runs a program in the foreground and waits, or starts it in the
 * background. */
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
        kprintf("Unknown command or program: %s (type 'help')\n", name);
        return;
    }
    if (background) {
        kprintf("[%d] %s running in the background\n", id, name);
        return;
    }
    int code;
    if (process_wait(id, &code) && code != 0)
        kprintf("[%s] exit code %d\n", name, code);
}

static void cmd_run(char *arg)
{
    char *rest = split_word(arg);
    if (arg[0])
        run_program(arg, rest);
    else
        kprintf("Usage: run <program> [argument] [&]\n");
}

static void cmd_kill(char *arg)
{
    int id = parse_number(arg);
    if (id >= 0 && task_kill(id))
        kprintf("Task %d stopped\n", id);
    else
        kprintf("Cannot stop '%s' (only user programs can be stopped)\n", arg);
}

/* Reads address 0 in the kernel on purpose to show the exception handler: the system halts.
 * (A division by zero would be the classic demo, but only x86 traps it: on aarch64 the
 * division instruction simply returns 0.) Address 0 is never mapped (paging.c), so this is a
 * page fault on x86 and a data abort on aarch64. */
static void cmd_fault(char *arg)
{
    (void)arg;
    /* volatile: gcc must not see that the address is 0, or it would treat the access as
     * undefined behaviour and drop it */
    volatile uintptr_t address = 0;
    kprintf("%d\n", *(volatile int *)address);
}

static const struct command {
    const char *name;
    const char *help;
    void (*run)(char *arg);
} commands[] = {
    { "help",    "list the commands",                      cmd_help },
    { "clear",   "clear the screen",                       cmd_clear },
    { "echo",    "echo <text> [> file]: print or save text", cmd_echo },
    { "mem",     "memory map and free memory",             cmd_mem },
    { "screen",  "screen and font information",            cmd_screen },
    { "font",    "font [name]: list or change fonts",      cmd_font },
    { "uptime",  "time since boot",                        cmd_uptime },
    { "ls",      "list the files",                         cmd_ls },
    { "cat",     "cat <file>: print a file",               cmd_cat },
    { "rm",      "rm <file>: delete a user file",          cmd_rm },
    { "cp",      "cp <source> <target>: copy a file",      cmd_cp },
    { "run",     "run <program> [argument] [&]",           cmd_run },
    { "ps",      "list the tasks",                         cmd_ps },
    { "kill",    "kill <id>: stop a program",              cmd_kill },
    { "fault",   "access address 0 in the kernel (halts)", cmd_fault },
};
#define COMMAND_COUNT (sizeof(commands) / sizeof(commands[0]))

static void cmd_help(char *arg)
{
    (void)arg;
    for (size_t i = 0; i < COMMAND_COUNT; i++)
        kprintf("  %-8s %s\n", commands[i].name, commands[i].help);
    kprintf("Other words are program names, e.g. hello, edit test.c, test.c (compile + run).\n");
}

static void execute(char *line)
{
    while (*line == ' ')
        line++;
    if (*line == '\0')
        return;
    char *arg = split_word(line);
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        if (strcmp(commands[i].name, line) == 0) {
            commands[i].run(arg);
            return;
        }
    }
    run_program(line, arg);             /* Not built in: a program of that name */
}

void shell_run(const struct boot_info *bi)
{
    boot_info = bi;
    char line[LINE_MAX];
    kprintf("Type 'help' for the commands; programs run by name (e.g. hello, welcome.c).\n");
    for (;;) {
        fbcon_set_color(COLOR_LIGHT_GREEN, COLOR_BLACK);
        kprintf("> ");
        fbcon_set_color(COLOR_LIGHT_GRAY, COLOR_BLACK);
        tty_read_line(line, sizeof(line));
        execute(line);
    }
}
