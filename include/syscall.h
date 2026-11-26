/*
 * syscall.h — Kullanıcı programları ile çekirdek arasındaki sistem çağrısı sözleşmesi.
 *
 * Çağrı: "int 0x80"; numara RAX'ta, argümanlar RDI, RSI, RDX'te; sonuç RAX'ta.
 * Hata durumunda sonuç SYS_ERROR'dur.
 */
#ifndef SYSCALL_H
#define SYSCALL_H

enum syscall_number {
    SYS_EXIT,       /* exit(kod)               : programı bitirir */
    SYS_WRITE,      /* write(metin, uzunluk)   : konsola yazar, yazılan bayt sayısı */
    SYS_SLEEP,      /* sleep(ms)               : uyur */
    SYS_UPTIME,     /* uptime()                : açılıştan beri geçen ms */
    SYS_GETPID,     /* getpid()                : görev numarası */
};

#define SYS_ERROR ((unsigned long)-1)

#endif
