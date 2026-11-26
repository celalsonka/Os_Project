/*
 * kprintf.h — Kernel'in printf'i.
 *
 * Desteklenen biçim: %[-0][genişlik][l|ll|z](d i u x X c s p %)
 *   -  sola yasla     0  sayıyı sıfırla doldur     %p = "0x" + 16 onaltılık basamak
 * Genişlik %s'te bayt değil karakter (kod noktası) sayar; Türkçe metinler de hizalanır.
 * format(printf) özniteliği sayesinde gcc argüman tiplerini derleme anında denetler.
 */
#ifndef KPRINTF_H
#define KPRINTF_H

#include <stdarg.h>
#include <stddef.h>

/* Konsola (seri port + ekran) yazar; yazılan karakter sayısını döndürür. */
int kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int kvprintf(const char *fmt, va_list ap) __attribute__((format(printf, 1, 0)));

/* buf'a en çok size-1 karakter yazar ve sonlandırır; tam uzunluğu döndürür. */
int ksnprintf(char *buf, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif
