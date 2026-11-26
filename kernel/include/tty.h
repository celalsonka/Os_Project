/*
 * tty.h — Klavye girdisi: satır okuma, ön plan görevi, Ctrl+C.
 */
#ifndef TTY_H
#define TTY_H

#include <stddef.h>

/* Enter'a kadar bir satır okur (yazılanı ekrana yansıtır, Backspace ile siler);
 * satırı '\0' ile sonlandırır, uzunluğunu döndürür. Yalnızca ön plan görevi okuyabilir;
 * diğerleri ön plana geçene kadar bekler. */
size_t tty_read_line(char *line, size_t size);

/* Klavyeyi okuyabilecek görev (0 = kabuk). Ctrl+C ön plandaki programı durdurur. */
void tty_set_foreground(int task_id);
int tty_foreground(void);

#endif
