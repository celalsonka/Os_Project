/*
 * process.h — Kullanıcı programlarını (halka 3) başlatma.
 */
#ifndef PROCESS_H
#define PROCESS_H

#include <stddef.h>

/* Düz binary programı yeni bir adres alanına yükleyip görev olarak başlatır.
 * Görev numarasını, başarısızsa -1 döndürür. */
int process_start(const char *name, const void *image, size_t size);

#endif
