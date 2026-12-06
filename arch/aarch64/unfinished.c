/*
 * unfinished.c — TEMPORARY: the parts of arch.h not yet written for aarch64.
 * Each function stops the kernel with a clear message. The file shrinks with every step of
 * the Pi port and is deleted when it is empty.
 */
#include "arch.h"
#include "panic.h"

#define TODO() panic("%s: not written for aarch64 yet", __func__)

void arch_init(void) { TODO(); }
void arch_enable_interrupts(void) { TODO(); }
uint64_t arch_irq_save(void) { return 0; }
void arch_irq_restore(uint64_t state) { (void)state; }
void arch_wait_for_interrupt(void) { TODO(); }
void arch_paging_init(const struct boot_info *bi) { (void)bi; TODO(); }
bool arch_map(uint64_t s, uint64_t v, uint64_t p, int f) { (void)s; (void)v; (void)p; (void)f; TODO(); }
bool arch_translate(uint64_t s, uint64_t v, uint64_t *p, int *f) { (void)s; (void)v; (void)p; (void)f; TODO(); }
uint64_t arch_space_create(void) { TODO(); }
void arch_space_destroy(uint64_t space) { (void)space; TODO(); }
void arch_space_switch(uint64_t space) { (void)space; TODO(); }
uint64_t arch_stack_init(uint64_t top, void (*entry)(void)) { (void)top; (void)entry; TODO(); }
void arch_context_switch(uint64_t *save_sp, uint64_t new_sp) { (void)save_sp; (void)new_sp; TODO(); }
void arch_set_kernel_stack(uint64_t top) { (void)top; TODO(); }
void arch_enter_user(uint64_t e, uint64_t s, uint64_t a) { (void)e; (void)s; (void)a; TODO(); }
bool arch_disk_read(int d, uint64_t l, void *b) { (void)d; (void)l; (void)b; TODO(); }
bool arch_disk_write(int d, uint64_t l, const void *b) { (void)d; (void)l; (void)b; TODO(); }
bool arch_disk_flush(int disk) { (void)disk; TODO(); }
