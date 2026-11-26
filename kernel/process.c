/*
 * process.c — Kullanıcı programları: yükleme, sistem çağrıları, hata yönetimi.
 *
 * Program, USER_SPACE_BASE adresine bağlanmış düz bir binary'dir (user/user.ld).
 * Yükleme: yeni adres alanı -> programı sayfalara kopyala (U=1) -> yığın sayfaları ->
 * görevi başlat; görev ilk çalıştığında arch_enter_user ile halka 3'e geçer.
 * Program çekirdekten yalnızca sistem çağrılarıyla hizmet ister; çekirdek ona verilen her
 * adresi denetler (programın kendi sayfası mı?), çünkü programa güvenilmez.
 * Program bir işlemci hatası yaparsa (ör. çekirdek belleğine yazmak) yalnızca o sonlanır.
 */
#include "process.h"

#include <stdint.h>

#include "arch.h"
#include "console.h"
#include "kprintf.h"
#include "pmm.h"
#include "string.h"
#include "syscall.h"
#include "task.h"

#define CODE_BASE    USER_SPACE_BASE
#define STACK_TOP    (USER_SPACE_BASE + 0x40000000)    /* Kodun 1 GiB üstü, aşağı büyür */
#define STACK_PAGES  4
#define MAX_IMAGE    (1024 * 1024)
#define MAX_WRITE    4096

static void enter_program(void *arg)
{
    (void)arg;
    /* -8: C çağrı kuralı, fonksiyona girişte RSP % 16 == 8 bekler */
    arch_enter_user(CODE_BASE, STACK_TOP - 8);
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

int process_start(const char *name, const void *image, size_t size)
{
    if (size == 0 || size > MAX_IMAGE)
        return -1;
    uint64_t space = arch_space_create();
    if (!space)
        return -1;
    struct task *t = NULL;
    if (map_user(space, CODE_BASE, image, size) &&
        map_user(space, STACK_TOP - STACK_PAGES * PAGE_SIZE, NULL, STACK_PAGES * PAGE_SIZE))
        t = task_create(name, enter_program, NULL, space);
    if (!t) {
        arch_space_destroy(space);
        return -1;
    }
    return t->id;
}

/* [addr, addr+len) tamamen programın kendi sayfalarında mı? */
static bool user_buffer_ok(uint64_t addr, uint64_t len)
{
    if (len > MAX_WRITE || addr < USER_SPACE_BASE || addr + len > USER_SPACE_END)
        return false;
    for (uint64_t page = addr & ~(uint64_t)(PAGE_SIZE - 1); page < addr + len; page += PAGE_SIZE) {
        uint64_t phys;
        int flags;
        if (!arch_translate(task_current()->space, page, &phys, &flags) || !(flags & MAP_USER))
            return false;
    }
    return true;
}

/* Kesme kapısından gelindiği için kesmeler kapalı: her çağrı bölünmeden çalışır. */
uint64_t kernel_syscall(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3)
{
    (void)a3;
    struct task *self = task_current();
    switch (num) {
    case SYS_EXIT:
        if (a1)
            kprintf("[%s] cikis kodu %ld\n", self->name, (int64_t)a1);
        task_exit();
    case SYS_WRITE:
        if (!user_buffer_ok(a1, a2))
            return SYS_ERROR;
        for (uint64_t i = 0; i < a2; i++)       /* Programın adres alanı etkin: doğrudan okunur */
            console_putc(((const char *)a1)[i]);
        return a2;
    case SYS_SLEEP:
        task_sleep(a1);
        return 0;
    case SYS_UPTIME:
        return uptime_ms();
    case SYS_GETPID:
        return (uint64_t)self->id;
    default:
        return SYS_ERROR;
    }
}

void kernel_user_fault(void)
{
    struct task *self = task_current();
    kprintf("[%s] gorev %d sonlandirildi.\n", self->name, self->id);
    task_exit();
}
