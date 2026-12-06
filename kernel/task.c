/*
 * task.c — Tasks and the scheduler (round robin, preemptive).
 *
 * Every task has its own kernel stack. Switching tasks = saving the current task's registers
 * on its own stack and continuing on the other task's stack (arch_context_switch). Tasks form
 * a circular list; the scheduler picks the next ready one (round robin). When none is ready
 * the "idle" task runs and puts the CPU to sleep until an interrupt.
 * Preemptive: every TIME_SLICE ticks the timer interrupt forces a switch.
 * Waiting: a task waiting for an event becomes BLOCKED and gives up the CPU; whoever produces
 * the event (e.g. the keyboard interrupt) wakes it with task_wake.
 * Life cycle (a simplified Unix): a finished task with a parent stays a ZOMBIE until the
 * parent collects its exit code with task_wait; without a parent it becomes DEAD at once.
 * On one CPU concurrency comes from interrupts; disabling them (arch_irq_save) while
 * touching shared data is a sufficient lock.
 * Sources: xv6 book, chapter 7 "Scheduling" (sleep/wakeup, wait/exit); OSDev "Context Switching".
 */
#include "task.h"

#include "arch.h"
#include "heap.h"
#include "kprintf.h"
#include "panic.h"
#include "usb.h"

#define STACK_SIZE  (16 * 1024)
#define TIME_SLICE  5               /* ticks = 50 ms */

/* The code running since boot (kernel_main -> command line) is the first task; its stack
 * is the one in entry.asm. */
static struct task boot_task = { .id = 0, .name = "shell", .state = TASK_READY };
static struct task *current = &boot_task;
static struct task *idle;
static volatile uint64_t ticks;
static int next_id = 1;

struct task *task_current(void)
{
    return current;
}

/* Runs when nothing else is ready: sleep until an interrupt, then switch at once to any
 * task it woke up. */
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
    idle = task_create("idle", idle_loop, NULL, 0, NULL);
    kassert(idle);
}

/* Where a new task starts: the "ret" of its first arch_context_switch lands here.
 * Task switches always happen with interrupts disabled; the new task enables them. */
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

/* Unlinks and frees DEAD tasks. A running task cannot free the stack it runs on, so the
 * dead are collected at the next task switch. */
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

/* Switches to the next ready task (or the idle task). Call with interrupts disabled. */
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
    if (next->stack)                        /* Interrupts from user mode will use this stack */
        arch_set_kernel_stack((uint64_t)next->stack + STACK_SIZE);
    arch_context_switch(&prev->sp, next->sp);
}

void kernel_timer_tick(void)
{
    ticks++;
    usb_poll();                         /* The USB keyboard is polled, not interrupt driven */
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

/* Ends a task: its children lose their parent (zombie children are collected at once); if
 * it has a parent it becomes a zombie and wakes the parent. Call with interrupts disabled. */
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
        task_wake(t);                       /* The parent waits on the child itself */
}

void task_exit(int code)
{
    arch_irq_save();
    kassert(current != &boot_task && current != idle);
    finish(current, code);
    schedule();
    panic("a finished task ran again");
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
        while (t->state != TASK_ZOMBIE)     /* t is not freed before it is a zombie */
            task_block(t);
        *exit_code = t->exit_code;
        t->state = TASK_DEAD;
    }
    arch_irq_restore(irq);
    return ok;
}

/* Stops a user program. If called from an interrupt (Ctrl+C) for the running task itself,
 * this never returns: the scheduler switches to another task. */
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
    static const char *const state_names[] = { "ready", "sleeping", "blocked", "zombie", "dead" };
    uint64_t irq = arch_irq_save();
    kprintf("  %-4s %-9s %s\n", "ID", "State", "Name");
    struct task *t = &boot_task;
    do {
        kprintf("  %-4d %-9s %s%s\n", t->id, state_names[t->state], t->name,
                t->space ? "" : " (kernel)");
        t = t->next;
    } while (t != &boot_task);
    arch_irq_restore(irq);
}

uint64_t uptime_ms(void)
{
    return ticks * 1000 / TIMER_HZ;
}
