/*
 * process.h — Kullanıcı programlarını (halka 3) başlatma ve bekleme.
 */
#ifndef PROCESS_H
#define PROCESS_H

#include <stdbool.h>

/* Dosya sistemindeki programı yeni bir adres alanında başlatır; ".tr" uzantılı dosyalar
 * "yorumla" programıyla açılır. attach: çağıran görev çocuğun çıkış kodunu bekleyecek
 * (process_wait); false ise program sahipsizdir (arka plan). Görev no ya da -1 döndürür. */
int process_spawn(const char *name, const char *arg, bool attach);

/* Çocuk bitene kadar bekler. Çağıran ön plandaysa klavye bu sürede çocuğa geçer. */
bool process_wait(int id, int *exit_code);

#endif
