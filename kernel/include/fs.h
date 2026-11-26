/*
 * fs.h — Dosya sistemi: iki bölüm, tek biçim (include/fs_format.h).
 *
 *   "sistem"    : açılış diskinde (FS_LBA'dan itibaren), salt okunur — programlar, belgeler
 *   "kullanici" : ikinci diskte, yazılabilir — kullanıcının dosyaları, kalıcı
 * Dosyalar bütün olarak okunur ve yazılır. Ad arandığında önce kullanıcı bölümüne,
 * sonra sistem bölümüne bakılır.
 */
#ifndef FS_H
#define FS_H

#include <stddef.h>

/* Bölümleri bağlar ve durumlarını yazdırır. */
void fs_init(void);

/* Dosya boyutu; dosya yoksa -1. */
long fs_size(const char *name);

/* En çok max bayt okur; okunan bayt sayısını, dosya yok ya da hata ise -1 döndürür. */
long fs_read(const char *name, void *buf, size_t max);

/* Kullanıcı bölümünde dosyayı oluşturur ya da tamamen değiştirir.
 * Başarıda NULL, aksi halde hatanın açıklamasını döndürür. */
const char *fs_write(const char *name, const void *data, size_t size);
const char *fs_delete(const char *name);

void fs_list(void);

#endif
