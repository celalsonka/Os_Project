/*
 * process.c — User programs: loading, system calls, faults.
 *
 * An executable (include/exe.h) is a flat image linked at USER_SPACE_BASE with a 16-byte
 * header that gives the total memory it needs. Layout of a program's address space:
 *   CODE_BASE        header + code + data, then zeroed memory up to memory_size (.bss)
 *   ARG_ADDR         the argument string given to the program (top of the stack area)
 *   below ARG_ADDR   the stack, growing down
 * A program asks the kernel for services only through system calls. The kernel checks every
 * address it is given (is it the program's own page?), because programs are not trusted.
 * If a program causes a CPU fault (e.g. writes to kernel memory) only that program ends.
 */
#include "process.h"

#include <stdint.h>

#include "arch.h"
#include "console.h"
#include "exe.h"
#include "fb.h"
#include "fbcon.h"
#include "fs.h"
#include "heap.h"
#include "kprintf.h"
#include "pmm.h"
#include "string.h"
#include "syscall.h"
#include "task.h"
#include "tty.h"

#define CODE_BASE    USER_SPACE_BASE
#define STACK_TOP    (USER_SPACE_BASE + 0x40000000)     /* 1 GiB above the code */
#define STACK_PAGES  16                                 /* 64 KiB */
#define ARG_MAX      256
#define ARG_ADDR     (STACK_TOP - ARG_MAX)
#define NAME_MAX     16                                 /* "8.3" names fit easily */
#define MAX_IO       (256 * 1024)   /* Most bytes moved by one call (it runs with interrupts off). Files
                                       are written whole: DOOM's largest savegame (176 KiB) must fit */
#define C_EXTENSION  ".c"
#define COMPILER     "cc"

static int screen_task;                 /* The task whose picture is on the screen (0 = text) */

static void enter_program(void *arg)
{
    (void)arg;
    /* ARG_ADDR - 8: the C calling convention expects RSP % 16 == 8 on function entry */
    arch_enter_user(CODE_BASE + EXE_HEADER_SIZE, ARG_ADDR - 8, ARG_ADDR);
}

/* Maps size bytes of fresh pages at virt and copies data_size bytes of data into them. */
static bool map_user(uint64_t space, uint64_t virt, const uint8_t *data, size_t data_size, size_t size)
{
    for (size_t off = 0; off < size; off += PAGE_SIZE) {
        uint64_t page = pmm_alloc();            /* Zeroed: this is what makes .bss zero */
        if (!page || !arch_map(space, virt + off, page, MAP_WRITE | MAP_EXEC | MAP_USER)) {
            if (page)
                pmm_free(page);
            return false;
        }
        if (off < data_size) {                  /* Filled through its physical address (identity mapped) */
            memcpy((void *)page, data + off, data_size - off < PAGE_SIZE ? data_size - off : PAGE_SIZE);
            arch_code_written(page, PAGE_SIZE);
        }
    }
    return true;
}

/* Puts the image into a new address space; returns 0 if it is not a valid executable. */
static uint64_t build_space(const uint8_t *image, size_t size, const char *arg)
{
    const struct exe_header *h = (const struct exe_header *)image;
    if (size < EXE_HEADER_SIZE || h->magic != EXE_MAGIC || h->memory_size < size ||
        h->memory_size > EXE_MEMORY_MAX)
        return 0;
    uint64_t space = arch_space_create();
    if (!space)
        return 0;
    uint64_t phys;
    int flags;
    if (map_user(space, CODE_BASE, image, size, h->memory_size) &&
        map_user(space, STACK_TOP - STACK_PAGES * PAGE_SIZE, NULL, 0, STACK_PAGES * PAGE_SIZE) &&
        arch_translate(space, ARG_ADDR, &phys, &flags)) {
        ksnprintf((char *)phys, ARG_MAX, "%s", arg);    /* The argument fits in one page */
        return space;
    }
    arch_space_destroy(space);
    return 0;
}

static bool has_extension(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    return n > e && strcmp(name + n - e, ext) == 0;
}

int process_spawn(const char *name, const char *arg, bool attach)
{
    char compile_arg[ARG_MAX];
    if (has_extension(name, C_EXTENSION)) {     /* "hello.c": compile it and run the result */
        ksnprintf(compile_arg, sizeof(compile_arg), "-r %s", name);
        arg = compile_arg;
        name = COMPILER;
    }
    long size = fs_size(name);
    if (size <= 0 || size > EXE_MEMORY_MAX)
        return -1;
    uint8_t *image = kmalloc((size_t)size);
    uint64_t space = 0;
    if (image && fs_read(name, image, 0, (size_t)size) == size)
        space = build_space(image, (size_t)size, arg);
    kfree(image);
    if (!space)
        return -1;
    struct task *t = task_create(name, enter_program, NULL, space, attach ? task_current() : NULL);
    if (!t) {
        arch_space_destroy(space);
        return -1;
    }
    return t->id;
}

bool process_wait(int id, int *exit_code)
{
    int self = task_current()->id;
    bool foreground = tty_foreground() == self;
    if (foreground)                             /* While we wait, the keyboard belongs to the child */
        tty_set_foreground(id);
    bool ok = task_wait(id, exit_code);
    if (foreground)
        tty_set_foreground(self);
    /* The program ended with its picture still up (a game that quit or was stopped): give the
     * screen back to the console. If it wrote text after drawing, that text is left alone. */
    if (ok && id == screen_task) {
        fbcon_clear();
        screen_task = 0;
    }
    return ok;
}

/* Is [addr, addr+len) entirely inside the program's own pages? */
static bool user_pages_ok(uint64_t addr, uint64_t len)
{
    /* addr + len is not computed: it could wrap around past 2^64 and pass the test */
    if (addr < USER_SPACE_BASE || addr > USER_SPACE_END || len > USER_SPACE_END - addr)
        return false;
    for (uint64_t page = addr & ~(uint64_t)(PAGE_SIZE - 1); page < addr + len; page += PAGE_SIZE) {
        uint64_t phys;
        int flags;
        if (!arch_translate(task_current()->space, page, &phys, &flags) || !(flags & MAP_USER))
            return false;
    }
    return true;
}

static bool user_buffer_ok(uint64_t addr, uint64_t len)
{
    return len <= MAX_IO && user_pages_ok(addr, len);
}

/* Copies a string given by the program (at most size-1 bytes) into a kernel buffer. */
static bool copy_user_string(char *dst, uint64_t src, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        if ((i == 0 || (src + i) % PAGE_SIZE == 0) && !user_buffer_ok(src + i, 1))
            return false;
        dst[i] = ((const char *)src)[i];
        if (dst[i] == '\0')
            return true;
    }
    return false;                               /* No terminator: too long */
}

static uint64_t sys_spawn(uint64_t name_ptr, uint64_t arg_ptr)
{
    char name[NAME_MAX], arg[ARG_MAX];
    if (!copy_user_string(name, name_ptr, sizeof(name)) || !copy_user_string(arg, arg_ptr, sizeof(arg)))
        return SYS_ERROR;
    int id = process_spawn(name, arg, true);
    return id < 0 ? SYS_ERROR : (uint64_t)id;
}

static uint64_t sys_file(uint64_t num, uint64_t name_ptr, uint64_t buf, uint64_t len, uint64_t offset)
{
    char name[NAME_MAX];
    if (!copy_user_string(name, name_ptr, sizeof(name)))
        return SYS_ERROR;
    if (num == SYS_FILE_DELETE)
        return fs_delete(name) ? SYS_ERROR : 0;
    if (num == SYS_FILE_SIZE) {
        long size = fs_size(name);
        return size < 0 ? SYS_ERROR : (uint64_t)size;
    }
    if (!user_buffer_ok(buf, len))
        return SYS_ERROR;
    if (num == SYS_FILE_WRITE)
        return fs_write(name, (const void *)buf, len) ? SYS_ERROR : 0;
    long n = fs_read(name, (void *)buf, num == SYS_FILE_READ_AT ? offset : 0, len);
    return n < 0 ? SYS_ERROR : (uint64_t)n;
}

/* A frame may be larger than MAX_IO (a 1024x768 one is 3 MiB): its size is bounded by the
 * screen instead. */
static uint64_t sys_draw(uint64_t pixels, uint64_t width, uint64_t height)
{
    const struct framebuffer_info *fb = fb_info();
    if (width == 0 || height == 0 || width > fb->width || height > fb->height ||
        !user_pages_ok(pixels, width * height * sizeof(uint32_t)))
        return SYS_ERROR;
    fb_draw_image((const uint32_t *)pixels, (uint32_t)width, (uint32_t)height);
    screen_task = task_current()->id;
    return 0;
}

/* Entered through an interrupt gate, so interrupts are off: each call runs without being
 * preempted until it blocks. The program's address space is active, so checked user
 * addresses can be accessed directly. */
uint64_t kernel_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4)
{
    switch (num) {
    case SYS_EXIT:
        task_exit((int)a1);
    case SYS_WRITE:
        if (!user_buffer_ok(a1, a2))
            return SYS_ERROR;
        if (task_current()->id == screen_task)  /* Back to text: keep it at the program's end */
            screen_task = 0;
        for (uint64_t i = 0; i < a2; i++)
            console_putc(((const char *)a1)[i]);
        return a2;
    case SYS_SLEEP:
        task_sleep(a1);
        return 0;
    case SYS_UPTIME:
        return uptime_ms();
    case SYS_GETPID:
        return (uint64_t)task_current()->id;
    case SYS_READ:
        if (a2 == 0 || !user_buffer_ok(a1, a2))
            return SYS_ERROR;
        return tty_read_line((char *)a1, a2);
    case SYS_SPAWN:
        return sys_spawn(a1, a2);
    case SYS_WAIT: {
        int code;
        return process_wait((int)a1, &code) ? (uint64_t)code : SYS_ERROR;
    }
    case SYS_FILE_READ:
    case SYS_FILE_WRITE:
    case SYS_FILE_DELETE:
    case SYS_FILE_SIZE:
    case SYS_FILE_READ_AT:
        return sys_file(num, a1, a2, a3, a4);
    case SYS_DRAW:
        return sys_draw(a1, a2, a3);
    case SYS_KEY_EVENT:
        return tty_key_event();
    case SYS_READ_KEY:
        return tty_read_key(a1 != 0);
    default:
        return SYS_ERROR;
    }
}

void kernel_user_fault(void)
{
    struct task *self = task_current();
    kprintf("[%s] task %d terminated.\n", self->name, self->id);
    task_exit(EXIT_KILLED);
}
