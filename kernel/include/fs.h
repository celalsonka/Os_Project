/*
 * fs.h — Salt okunur dosya sistemi (diskteki tar arşivi).
 */
#ifndef FS_H
#define FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct file {
    char name[100];
    uint32_t size;
    uint64_t lba;           /* İçeriğin diskteki ilk sektörü */
};

/* Arşivi diskten okuyup dosya listesini kurar; disk/arşiv yoksa false. */
bool fs_init(void);

const struct file *fs_file(size_t i);       /* i sınır dışındaysa NULL */
const struct file *fs_find(const char *name);

/* İçeriği heap'e okur ve sonuna '\0' koyar (metin dosyaları için); kfree ile bırakılır. */
void *fs_read(const struct file *f);

#endif
