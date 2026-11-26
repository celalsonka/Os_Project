/*
 * task.c — Görevler ve zamanlayıcı (round-robin, kesintili).
 *
 * Her görevin kendi çekirdek yığını vardır. Görev değiştirmek = şu anki görevin yazmaçlarını
 * kendi yığınına kaydedip diğerininkine geçmek (arch_context_switch). Görevler dairesel
 * bir listededir; zamanlayıcı sıradaki hazır görevi seçer (round-robin). Hazır görev yoksa
 * "bosta" görevi çalışır ve işlemciyi bir kesmeye kadar uyutur.
 * Kesintili (preemptive): her TIME_SLICE tikte zamanlayıcı kesmesi görevi zorla değiştirir.
 * Bekleme: bir olayı bekleyen görev BLOCKED olur ve işlemciyi bırakır; olayı üreten taraf
 * (ör. klavye kesmesi) task_wake ile uyandırır.
 * Görev yaşam döngüsü (Unix'in sade hali): biten görev, ebeveyni varsa çıkış kodunu
 * task_wait ile alana kadar ZOMBIE kalır; ebeveyni yoksa hemen DEAD olur ve toplanır.
 * Tek işlemcide eşzamanlılık kesmelerden gelir; ortak veriye dokunurken kesmeleri
 * kapatmak (arch_irq_save) yeterli kilittir.
 * Kaynak: xv6 kitabı, Bölüm 7 "Scheduling" (sleep/wakeup, wait/exit); OSDev "Context Switching".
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
static struct task *idle;
static volatile uint64_t ticks;
static int next_id = 1;

struct task *task_current(void)
{
    return current;
}

/* Hazır görev yokken çalışır: kesmeye kadar uyu, sonra uyanan görev varsa hemen ona geç. */
static void idle_loop(void *arg)
{
    (void)arg;
    for (;;) {
        arch_wait_for_interrupt();
        task_yield();
    }
}

void task_init(void)
{
    boot_task.next = &boot_task;
    idle = task_create("bosta", idle_loop, NULL, 0, NULL);
    kassert(idle);
}

/* Yeni görevin ilk çalıştığı yer: arch_context_switch'in "ret"i buraya düşer.
 * Görev değişimi hep kesmeler kapalıyken olur; yeni görev onları açar. */
static void task_start(void)
{
    arch_enable_interrupts();
    current->entry(current->arg);
    task_exit(0);
}

struct task *task_create(const char *name, void (*entry)(void *), void *arg, uint64_t space,
                         struct task *parent)
{
    struct task *t = kmalloc(sizeof(*t));
    void *stack = kmalloc(STACK_SIZE);
    if (!t || !stack) {
        kfree(t);
        kfree(stack);
        return NULL;
    }
    *t = (struct task){ .state = TASK_READY, .stack = stack, .space = space,
                        .parent = parent, .entry = entry, .arg = arg };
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

/* DEAD görevleri listeden çıkarıp serbest bırak. Çalışan görev kendi yığınını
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

/* Sıradaki hazır görevi (yoksa boşta görevini) seçip ona geçer. Kesmeler kapalıyken çağrılmalı. */
static void schedule(void)
{
    reap();
    struct task *next = idle;
    for (struct task *t = current->next;; t = t->next) {
        if (t->state == TASK_READY && t != idle) {
            next = t;
            break;
        }
        if (t == current)
            break;
    }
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

void task_block(const void *channel)
{
    current->channel = channel;
    current->state = TASK_BLOCKED;
    schedule();
}

void task_wake(const void *channel)
{
    uint64_t irq = arch_irq_save();
    struct task *t = current;
    do {
        if (t->state == TASK_BLOCKED && t->channel == channel)
            t->state = TASK_READY;
        t = t->next;
    } while (t != current);
    arch_irq_restore(irq);
}

/* Görevi bitirir: çocukları sahipsiz kalır (zombi olanlar hemen toplanır); ebeveyni varsa
 * zombi olup ebeveyni uyandırır. Kesmeler kapalıyken çağrılır. */
static void finish(struct task *t, int code)
{
    t->exit_code = code & 0xFF;
    for (struct task *u = t->next; u != t; u = u->next) {
        if (u->parent == t) {
            u->parent = NULL;
            if (u->state == TASK_ZOMBIE)
                u->state = TASK_DEAD;
        }
    }
    t->state = t->parent ? TASK_ZOMBIE : TASK_DEAD;
    if (t->parent)
        task_wake(t);                       /* Ebeveyn, çocuğun kendisini kanal olarak bekler */
}

void task_exit(int code)
{
    arch_irq_save();
    kassert(current != &boot_task && current != idle);
    finish(current, code);
    schedule();
    panic("biten gorev yeniden calisti");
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

bool task_wait(int id, int *exit_code)
{
    uint64_t irq = arch_irq_save();
    struct task *t = find(id);
    bool ok = t && t->parent == current;
    if (ok) {
        while (t->state != TASK_ZOMBIE)     /* Zombi olana kadar t serbest bırakılmaz */
            task_block(t);
        *exit_code = t->exit_code;
        t->state = TASK_DEAD;
    }
    arch_irq_restore(irq);
    return ok;
}

/* Kullanıcı programını durdurur. Kesme içinden (Ctrl+C) çalışan görevin kendisi
 * durdurulursa buradan hiç dönülmez: zamanlayıcı başka göreve geçer. */
bool task_kill(int id)
{
    uint64_t irq = arch_irq_save();
    struct task *t = find(id);
    bool ok = t && t->space && (t->state == TASK_READY || t->state == TASK_SLEEPING ||
                                t->state == TASK_BLOCKED);
    if (ok) {
        finish(t, EXIT_KILLED);
        if (t == current)
            schedule();
    }
    arch_irq_restore(irq);
    return ok;
}

void task_print_all(void)
{
    static const char *const state_names[] = { "hazir", "uyuyor", "bekliyor", "zombi", "bitti" };
    uint64_t irq = arch_irq_save();
    kprintf("  %-4s %-9s %s\n", "No", "Durum", "Ad");
    struct task *t = &boot_task;
    do {
        kprintf("  %-4d %-9s %s%s\n", t->id, state_names[t->state], t->name,
                t->space ? "" : " (cekirdek)");
        t = t->next;
    } while (t != &boot_task);
    arch_irq_restore(irq);
}

uint64_t uptime_ms(void)
{
    return ticks * 1000 / TIMER_HZ;
}
