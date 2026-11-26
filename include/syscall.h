/*
 * syscall.h — Kullanıcı programları ile çekirdek arasındaki sözleşme.
 *
 * Çağrı: "int 0x80"; numara RAX'ta, argümanlar RDI, RSI, RDX'te; sonuç RAX'ta.
 * Hata durumunda sonuç SYS_ERROR'dur. Program main(const char *arg) ile başlar.
 */
#ifndef SYSCALL_H
#define SYSCALL_H

enum syscall_number {
    SYS_EXIT,           /* exit(kod)                     : programı bitirir (kod 0-255) */
    SYS_WRITE,          /* write(metin, uzunluk)         : konsola yazar */
    SYS_SLEEP,          /* sleep(ms) */
    SYS_UPTIME,         /* uptime()                      : açılıştan beri geçen ms */
    SYS_GETPID,         /* getpid()                      : görev numarası */
    SYS_READ,           /* read(tampon, boyut)           : klavyeden bir satır, uzunluğu */
    SYS_SPAWN,          /* spawn(ad, argüman)            : program başlatır, görev numarası */
    SYS_WAIT,           /* wait(no)                      : çocuk bitene kadar bekler, çıkış kodu */
    SYS_FILE_READ,      /* file_read(ad, tampon, boyut)  : dosyayı okur, okunan bayt */
    SYS_FILE_WRITE,     /* file_write(ad, veri, boyut)   : dosyayı yazar (yoksa oluşturur), 0 */
    SYS_FILE_DELETE,    /* file_delete(ad)               : 0 */
};

#define SYS_ERROR ((unsigned long)-1)
#define PROGRAM_BSS_MAX (256 * 1024)    /* Programın .bss'i en çok (user/user.ld denetler) */

#endif
