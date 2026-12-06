/*
 * unfinished.c — TEMPORARY: the parts of arch.h not yet written for aarch64.
 * Each function stops the kernel with a clear message. The file shrinks with every step of
 * the Pi port and is deleted when it is empty.
 */
#include "arch.h"
#include "panic.h"

#define TODO() panic("%s: not written for aarch64 yet", __func__)

bool arch_disk_read(int d, uint64_t l, void *b) { (void)d; (void)l; (void)b; TODO(); }
bool arch_disk_write(int d, uint64_t l, const void *b) { (void)d; (void)l; (void)b; TODO(); }
bool arch_disk_flush(int disk) { (void)disk; TODO(); }
