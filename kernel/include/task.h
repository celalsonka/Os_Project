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
    TASK_DEAD,          /* Bitti; kaynakları zamanlayıcı tarafından serbest bırakılacak */
};

struct task {
    int id;
    char name[16];
    enum task_state state;
    uint64_t sp;                /* Görev çalışmıyorken kaydedilmiş çekirdek yığın işaretçisi */
    void *stack;                /* Çekirdek yığını (heap); açılış görevinde NULL */
    uint64_t space;             /* Adres alanı; 0 = çekirdek görevi */
    uint64_t wake_tick;
    void (*entry)(void *arg);
    void *arg;
    struct task *next;          /* Dairesel liste */
};

/* Çalışmakta olan kodu "kabuk" görevi (id 0) yapar. */
void task_init(void);

/* Yeni görev oluşturur ve sıraya koyar; bellek yoksa NULL. */
struct task *task_create(const char *name, void (*entry)(void *arg), void *arg, uint64_t space);

void task_yield(void);
void task_sleep(uint64_t ms);
_Noreturn void task_exit(void);

struct task *task_current(void);
bool task_alive(int id);
bool task_kill(int id);         /* Yalnızca kullanıcı programları; başarısızsa false */
void task_print_all(void);

uint64_t uptime_ms(void);

#endif
