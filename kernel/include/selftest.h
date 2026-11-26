/*
 * selftest.h — Açılışta kendi kütüphanemizi (kprintf, string, utf8, font) sınar.
 */
#ifndef SELFTEST_H
#define SELFTEST_H

/* Testleri çalıştırır, sonucu yazar; bir test bile başarısızsa panic. */
void selftest_run(void);

#endif
