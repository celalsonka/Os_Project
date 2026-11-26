/*
 * task.h — Tasks (kernel threads and user programs) and the scheduler.
 */
#ifndef TASK_H
#define TASK_H

#include <stdbool.h>
#include <stdint.h>

enum task_state {
    TASK_READY,         /* Running or waiting for its turn */
    TASK_SLEEPING,      /* Sleeping until wake_tick */
    TASK_BLOCKED,       /* Waiting for an event (channel); task_wake wakes it */
    TASK_ZOMBIE,        /* Finished; keeps its exit code until the parent calls task_wait */
    TASK_DEAD,          /* Finished; its resources are freed at the next task switch */
};

#define EXIT_KILLED 255             /* Exit code of a program that was stopped or faulted */

struct task {
    int id;
    char name[16];
    enum task_state state;
    uint64_t sp;                /* Saved kernel stack pointer while the task is not running */
    void *stack;                /* Kernel stack (heap); NULL for the boot task */
    uint64_t space;             /* Address space; 0 = kernel task */
    uint64_t wake_tick;
    const void *channel;        /* The event waited for while TASK_BLOCKED */
    struct task *parent;        /* Who will collect the exit code; NULL = nobody */
    int exit_code;
    void (*entry)(void *arg);
    void *arg;
    struct task *next;          /* Circular list */
};

/* Turns the running code into the "shell" task (id 0) and creates the idle task. */
void task_init(void);

/* Creates a task and makes it ready to run; NULL if out of memory. */
struct task *task_create(const char *name, void (*entry)(void *arg), void *arg, uint64_t space,
                         struct task *parent);

void task_yield(void);
void task_sleep(uint64_t ms);
_Noreturn void task_exit(int code);

/* Wait channels (xv6 "sleep/wakeup"): a channel is any address that stands for an event.
 * task_block must be called with interrupts DISABLED, so that no wake-up can slip in
 * between checking the condition and going to sleep. After waking up, check the condition
 * again (while loop). */
void task_block(const void *channel);
void task_wake(const void *channel);

/* Waits until child task id ends and returns its exit code; false if it is not our child. */
bool task_wait(int id, int *exit_code);

struct task *task_current(void);
bool task_kill(int id);         /* User programs only; false if not possible */
void task_print_all(void);

uint64_t uptime_ms(void);

#endif
