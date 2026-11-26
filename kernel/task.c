/*
 * task.c — Görevler ve zamanlayıcı (round-robin, kesintili).
 *
 * Her görevin kendi çekirdek yığını vardır. Görev değiştirmek = şu anki görevin yazmaçlarını
 * kendi yığınına kaydedip diğerininkine geçmek (arch_context_switch). Görevler dairesel
 * bir listededir; zamanlayıcı sıradaki hazır görevi seçer (round-robin).
 * Kesintili (preemptive): her TIME_SLICE tikte zamanlayıcı kesmesi görevi zorla değiştirir;
 * sonsuz döngüdeki bir program bile sistemi kilitleyemez.
 * Tek işlemcide eşzamanlılık kesmelerden gelir; ortak veriye dokunurken kesmeleri
 * kapatmak (arch_irq_save) yeterli kilittir.
 * Kaynak: xv6 kitabı, Bölüm 7 "Scheduling"; OSDev "Context Switching".
 */
#include "task.h"

#include "arch.h"
#include "heap.h"
#include "kprintf.h"
#include "panic.h"

#define STACK_SIZE  (16 * 1024)
#define TIME_SLICE  5               /* tik = 50 ms */

/* Açılıştan beri çalışan kod (kernel_main -> komut satırı) ilk görevdir; yığını entry.asm'de. */
static struct task boot_task = { .id = 0, .name = "kabuk", .state = TASK_READY };
static struct task *current = &boot_task;
static volatile uint64_t ticks;
static int next_id = 1;

void task_init(void)
{
    boot_task.next = &boot_task;
}

struct task *task_current(void)
{
    return current;
}

/* Yeni görevin ilk çalıştığı yer: arch_context_switch'in "ret"i buraya düşer.
 * Görev değişimi hep kesmeler kapalıyken olur; yeni görev onları açar. */
static void task_start(void)
{
    arch_enable_interrupts();
    current->entry(current->arg);
    task_exit();
}

struct task *task_create(const char *name, void (*entry)(void *), void *arg, uint64_t space)
{
    struct task *t = kmalloc(sizeof(*t));
    void *stack = kmalloc(STACK_SIZE);
    if (!t || !stack) {
        kfree(t);
        kfree(stack);
        return NULL;
    }
    *t = (struct task){ .state = TASK_READY, .stack = stack, .space = space,
                        .entry = entry, .arg = arg };
    ksnprintf(t->name, sizeof(t->name), "%s", name);
    t->sp = arch_stack_init((uint64_t)stack + STACK_SIZE, task_start);

    uint64_t irq = arch_irq_save();
    t->id = next_id++;
    t->next = current->next;
    current->next = t;
    arch_irq_restore(irq);
    return t;
}

static void free_task(struct task *t)
{
    if (t->space)
        arch_space_destroy(t->space);
    kfree(t->stack);
    kfree(t);
}

/* Biten görevleri listeden çıkarıp serbest bırak. Çalışan görev kendi yığınını
 * serbest bırakamaz; bu yüzden ölüler bir sonraki görev değişiminde toplanır. */
static void reap(void)
{
    struct task *prev = current;
    for (struct task *t = current->next; t != current; t = prev->next) {
        if (t->state == TASK_DEAD) {
            prev->next = t->next;
            free_task(t);
        } else {
            prev = t;
        }
    }
}

/* Sıradaki hazır görevi seçip ona geçer. Kesmeler kapalıyken çağrılmalı. */
static void schedule(void)
{
    reap();
    struct task *next = current->next;
    while (next->state != TASK_READY && next != current)
        next = next->next;
    if (next->state != TASK_READY)
        panic("calisacak gorev yok");      /* Kabuk hiç uyumadığı için olmamalı */
    if (next == current)
        return;

    struct task *prev = current;
    current = next;
    arch_space_switch(next->space);
    if (next->stack)                        /* Kullanıcı modundan gelen kesmeler bu yığına */
        arch_set_kernel_stack((uint64_t)next->stack + STACK_SIZE);
    arch_context_switch(&prev->sp, next->sp);
}

void kernel_timer_tick(void)
{
    ticks++;
    struct task *t = current;
    do {
        if (t->state == TASK_SLEEPING && t->wake_tick <= ticks)
            t->state = TASK_READY;
        t = t->next;
    } while (t != current);
    if (ticks % TIME_SLICE == 0)
        schedule();
}

void task_yield(void)
{
    uint64_t irq = arch_irq_save();
    schedule();
    arch_irq_restore(irq);
}

void task_sleep(uint64_t ms)
{
    uint64_t irq = arch_irq_save();
    current->wake_tick = ticks + (ms * TIMER_HZ + 999) / 1000;
    current->state = TASK_SLEEPING;
    schedule();
    arch_irq_restore(irq);
}

void task_exit(void)
{
    arch_irq_save();
    kassert(current != &boot_task);
    current->state = TASK_DEAD;
    schedule();
    panic("olu gorev yeniden calisti");
}

static struct task *find(int id)
{
    struct task *t = current;
    do {
        if (t->id == id)
            return t;
        t = t->next;
    } while (t != current);
    return NULL;
}

bool task_alive(int id)
{
    uint64_t irq = arch_irq_save();
    struct task *t = find(id);
    bool alive = t && t->state != TASK_DEAD;
    arch_irq_restore(irq);
    return alive;
}

bool task_kill(int id)
{
    uint64_t irq = arch_irq_save();
    struct task *t = find(id);
    bool ok = t && t->space && t != current && t->state != TASK_DEAD;
    if (ok)                 /* Kaynakları bir sonraki görev değişiminde toplanır */
        t->state = TASK_DEAD;
    arch_irq_restore(irq);
    return ok;
}

void task_print_all(void)
{
    static const char *const state_names[] = { "hazir", "uyuyor", "bitti" };
    uint64_t irq = arch_irq_save();
    kprintf("  %-4s %-8s %s\n", "No", "Durum", "Ad");
    struct task *t = &boot_task;
    do {
        kprintf("  %-4d %-8s %s%s\n", t->id, state_names[t->state], t->name,
                t->space ? "" : " (cekirdek)");
        t = t->next;
    } while (t != &boot_task);
    arch_irq_restore(irq);
}

uint64_t uptime_ms(void)
{
    return ticks * 1000 / TIMER_HZ;
}
