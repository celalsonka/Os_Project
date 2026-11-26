/*
 * process.c — Kullanıcı programları: yükleme, sistem çağrıları, hata yönetimi.
 *
 * Program, USER_SPACE_BASE adresine bağlanmış düz bir binary'dir (user/user.ld). Yerleşim:
 *   CODE_BASE        program imajı, ardından PROGRAM_BSS_MAX kadar sıfır bellek (.bss)
 *   ARG_ADDR         programa verilen argüman metni (yığının en üstü)
 *   ARG_ADDR - 8 ..  yığın, aşağı doğru büyür
 * Program çekirdekten yalnızca sistem çağrılarıyla hizmet ister. Çekirdek ona verilen her
 * adresi denetler (programın kendi sayfası mı?), çünkü programa güvenilmez.
 * Program bir işlemci hatası yaparsa (ör. çekirdek belleğine yazmak) yalnızca o sonlanır.
 */
#include "process.h"

#include <stdint.h>

#include "arch.h"
#include "console.h"
#include "fs.h"
#include "heap.h"
#include "kprintf.h"
#include "pmm.h"
#include "string.h"
#include "syscall.h"
#include "task.h"
#include "tty.h"

#define CODE_BASE    USER_SPACE_BASE
#define STACK_TOP    (USER_SPACE_BASE + 0x40000000)    /* Kodun 1 GiB üstü */
#define STACK_PAGES  4
#define ARG_MAX      256
#define ARG_ADDR     (STACK_TOP - ARG_MAX)
#define NAME_MAX     48
#define MAX_IMAGE    (1024 * 1024)
#define MAX_IO       (64 * 1024)                        /* Tek çağrıda en çok aktarılan bayt */
#define SCRIPT_EXT   ".tr"
#define INTERPRETER  "yorumla"

static void enter_program(void *arg)
{
    (void)arg;
    /* ARG_ADDR - 8: C çağrı kuralı, fonksiyona girişte RSP % 16 == 8 bekler */
    arch_enter_user(CODE_BASE, ARG_ADDR - 8, ARG_ADDR);
}

/* virt'ten itibaren size bayt için sayfa ayırıp eşler; data varsa içine kopyalar. */
static bool map_user(uint64_t space, uint64_t virt, const uint8_t *data, size_t size)
{
    for (size_t off = 0; off < size; off += PAGE_SIZE) {
        uint64_t page = pmm_alloc();
        if (!page || !arch_map(space, virt + off, page, MAP_WRITE | MAP_EXEC | MAP_USER)) {
            if (page)
                pmm_free(page);
            return false;
        }
        if (data)       /* Sayfa fiziksel adresinden (birebir eşli) doldurulur */
            memcpy((void *)page, data + off, size - off < PAGE_SIZE ? size - off : PAGE_SIZE);
    }
    return true;
}

/* İmajı yeni bir adres alanına yerleştirir; 0 = bellek yok. */
static uint64_t build_space(const uint8_t *image, size_t size, const char *arg)
{
    uint64_t space = arch_space_create();
    if (!space)
        return 0;
    size_t image_pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t phys;
    int flags;
    if (map_user(space, CODE_BASE, image, size) &&
        map_user(space, CODE_BASE + image_pages * PAGE_SIZE, NULL, PROGRAM_BSS_MAX + PAGE_SIZE) &&
        map_user(space, STACK_TOP - STACK_PAGES * PAGE_SIZE, NULL, STACK_PAGES * PAGE_SIZE) &&
        arch_translate(space, ARG_ADDR, &phys, &flags)) {
        ksnprintf((char *)phys, ARG_MAX, "%s", arg);    /* Argüman tek sayfaya sığar */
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
    if (has_extension(name, SCRIPT_EXT)) {      /* Betik: yorumlayıcı onu argüman olarak alır */
        arg = name;
        name = INTERPRETER;
    }
    long size = fs_size(name);
    if (size <= 0 || size > MAX_IMAGE)
        return -1;
    uint8_t *image = kmalloc((size_t)size);
    uint64_t space = 0;
    if (image && fs_read(name, image, (size_t)size) == size)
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
    if (foreground)
        tty_set_foreground(id);
    bool ok = task_wait(id, exit_code);
    if (foreground)
        tty_set_foreground(self);
    return ok;
}

/* [addr, addr+len) tamamen programın kendi sayfalarında mı? */
static bool user_buffer_ok(uint64_t addr, uint64_t len)
{
    if (len > MAX_IO || addr < USER_SPACE_BASE || addr + len > USER_SPACE_END)
        return false;
    for (uint64_t page = addr & ~(uint64_t)(PAGE_SIZE - 1); page < addr + len; page += PAGE_SIZE) {
        uint64_t phys;
        int flags;
        if (!arch_translate(task_current()->space, page, &phys, &flags) || !(flags & MAP_USER))
            return false;
    }
    return true;
}

/* Programın verdiği metni (en çok size-1 bayt) çekirdek tamponuna kopyalar. */
static bool copy_user_string(char *dst, uint64_t src, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        if ((i == 0 || (src + i) % PAGE_SIZE == 0) && !user_buffer_ok(src + i, 1))
            return false;
        dst[i] = ((const char *)src)[i];
        if (dst[i] == '\0')
            return true;
    }
    return false;                       /* Sonlandırıcı yok: çok uzun */
}

static uint64_t sys_spawn(uint64_t name_ptr, uint64_t arg_ptr)
{
    char name[NAME_MAX], arg[ARG_MAX];
    if (!copy_user_string(name, name_ptr, sizeof(name)) || !copy_user_string(arg, arg_ptr, sizeof(arg)))
        return SYS_ERROR;
    int id = process_spawn(name, arg, true);
    return id < 0 ? SYS_ERROR : (uint64_t)id;
}

static uint64_t sys_file(uint64_t num, uint64_t name_ptr, uint64_t buf, uint64_t len)
{
    char name[NAME_MAX];
    if (!copy_user_string(name, name_ptr, sizeof(name)))
        return SYS_ERROR;
    if (num == SYS_FILE_DELETE)
        return fs_delete(name) ? SYS_ERROR : 0;
    if (!user_buffer_ok(buf, len))
        return SYS_ERROR;
    if (num == SYS_FILE_WRITE)
        return fs_write(name, (const void *)buf, len) ? SYS_ERROR : 0;
    long n = fs_read(name, (void *)buf, len);
    return n < 0 ? SYS_ERROR : (uint64_t)n;
}

/* Kesme kapısından gelindiği için kesmeler kapalı: her çağrı, bloklanana kadar bölünmeden
 * çalışır. Programın adres alanı etkin olduğundan denetlenmiş adreslere doğrudan erişilir. */
uint64_t kernel_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3)
{
    switch (num) {
    case SYS_EXIT:
        task_exit((int)a1);
    case SYS_WRITE:
        if (!user_buffer_ok(a1, a2))
            return SYS_ERROR;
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
        return sys_file(num, a1, a2, a3);
    default:
        return SYS_ERROR;
    }
}

void kernel_user_fault(void)
{
    struct task *self = task_current();
    kprintf("[%s] gorev %d sonlandirildi.\n", self->name, self->id);
    task_exit(EXIT_KILLED);
}
