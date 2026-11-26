/*
 * task.h — Görevler (çekirdek iş parçacıkları ve kullanıcı programları) ve zamanlayıcı.
 */
#ifndef TASK_H
#define TASK_H

#include <stdbool.h>
#include <stdint.h>

enum task_state {
    TASK_READY,         /* Çalışıyor ya da sırasını bekliyor */
    TASK_SLEEPING,      /* wake_tick'e kadar uyuyor */
    TASK_BLOCKED,       /* Bir olayı bekliyor (channel); task_wake uyandırır */
    TASK_ZOMBIE,        /* Bitti; çıkış kodunu ebeveyni task_wait ile alana kadar bekler */
    TASK_DEAD,          /* Bitti; kaynakları bir sonraki görev değişiminde serbest bırakılır */
};

#define EXIT_KILLED 255             /* Durdurulan ya da hata yapan programın çıkış kodu */

struct task {
    int id;
    char name[16];
    enum task_state state;
    uint64_t sp;                /* Görev çalışmıyorken kaydedilmiş çekirdek yığın işaretçisi */
    void *stack;                /* Çekirdek yığını (heap); açılış görevinde NULL */
    uint64_t space;             /* Adres alanı; 0 = çekirdek görevi */
    uint64_t wake_tick;
    const void *channel;        /* TASK_BLOCKED iken beklenen olay */
    struct task *parent;        /* Çıkış kodunu bekleyecek görev; NULL = kimse beklemez */
    int exit_code;
    void (*entry)(void *arg);
    void *arg;
    struct task *next;          /* Dairesel liste */
};

/* Çalışmakta olan kodu "kabuk" görevi (id 0) yapar, boşta görevini oluşturur. */
void task_init(void);

/* Yeni görev oluşturur ve sıraya koyar; bellek yoksa NULL. */
struct task *task_create(const char *name, void (*entry)(void *arg), void *arg, uint64_t space,
                         struct task *parent);

void task_yield(void);
void task_sleep(uint64_t ms);
_Noreturn void task_exit(int code);

/* Bekleme kanalları (xv6 "sleep/wakeup"): kanal, beklenen olayı simgeleyen herhangi bir adres.
 * task_block kesmeler KAPALIYKEN çağrılır; böylece koşul denetimi ile uyuma arasında
 * uyandırma kaybolmaz. Uyanınca koşul yeniden denetlenmelidir (while döngüsü). */
void task_block(const void *channel);
void task_wake(const void *channel);

/* id'li çocuk görev bitene kadar bekler; çıkış kodunu verir. Çocuk değilse false. */
bool task_wait(int id, int *exit_code);

struct task *task_current(void);
bool task_kill(int id);         /* Yalnızca kullanıcı programları; başarısızsa false */
void task_print_all(void);

uint64_t uptime_ms(void);

#endif
