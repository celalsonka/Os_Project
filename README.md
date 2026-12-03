# Os_Project

Sıfırdan yazılmış 64-bit x86 işletim sistemi (bitirme projesi). Hazır bootloader (GRUB, UEFI) veya libc
kullanılmaz: yükleyici, kernel ve kütüphaneler tamamen bu depodaki koddur. Amaç, bir işletim sisteminin
açılıştan komut satırına kadar nasıl çalıştığını sade ve okunabilir bir kodla göstermek.

OS'in kendisi (kod, yorumlar, mesajlar) İngilizce; belgeler Türkçe.

## Özellikler
- **Açılış:** kendi iki aşamalı BIOS yükleyicimiz (NASM): A20, E820 bellek haritası, VBE 1024×768×32,
  protected mode → long mode → kernel
- **Kesmeler:** GDT, TSS, IDT, PIC, 100 Hz PIT zamanlayıcı
- **Bellek:** bitmap fiziksel bellek yöneticisi, NX korumalı sayfalama, program başına ayrı adres alanı, heap
- **Görevler:** kesintili round-robin zamanlayıcı, uyku, `spawn`/`wait`, arka plan programları
- **Kullanıcı modu:** halka 3, `int 0x80` sistem çağrıları; hatalı program yalnızca kendisi sonlanır
- **Donanım:** framebuffer metin konsolu, PSF fontlar, Türkçe Q klavye, COM1 seri port, ATA PIO disk
- **Dosya sistemi:** FAT16 (salt okunur sistem bölümü + kalıcı, yazılabilir kullanıcı diski)
- **OS içinde C:** satır editörü (`edit`) ve C alt kümesini doğrudan x86-64 makine koduna çeviren derleyici (`cc`)
- **Komut satırı:** `help ls cat rm cp run ps kill mem font uptime ...`; sonuna `&` arka planda çalıştırır

## Kurulum ve çalıştırma
Gerekenler (Linux / WSL2):
```
sudo apt install gcc binutils nasm make qemu-system-x86 dosfstools mtools console-setup-linux
```

| Komut | Ne yapar |
|---|---|
| `make` | derler, `build/os.img` disk imajını üretir |
| `make run` | QEMU'da pencereli açar |
| `make test` | derleyici testleri + QEMU'da uçtan uca test (ekran görüntüleri `build/screen*.png`) |
| `make reset-disk` | kalıcı kullanıcı diskini (`user.img`) ilk haline döndürür |
| `make clean` | `build/` klasörünü siler |

OS açıldıktan sonra örnek: `ls`, `hello`, `counter &`, `ps`, `edit test.c`, `test.c` (derle + çalıştır).

## Açılış akışı
```
BIOS → Stage 1 (0x7C00): diskten Stage 2'yi ve kernel'i okur
     → Stage 2: CPU kontrolü, A20, E820, VBE → protected mode → geçici sayfa tabloları → long mode
     → kernel (0x100000): GDT/IDT, PIC/PIT, bellek, sayfalama, heap, görevler, dosya sistemi → komut satırı
```

## Dizinler
| Dizin | İçerik |
|---|---|
| `boot/` | Stage 1 ve Stage 2 yükleyici |
| `arch/x86_64/` | mimariye özel kod: kesmeler, sayfalama, bağlam değişimi, disk, klavye, seri port |
| `kernel/` | ortak kernel: bellek, görevler, programlar, tty, FAT16, komut satırı, konsol |
| `include/` | sözleşmeler: `boot_info.h`, `syscall.h`, `exe.h` |
| `user/` | kullanıcı programları ve C derleyicisi (`cc.c`) |
| `fs/` | disklere konan dosyalar (libc, örnek C programları) |
| `tests/` | derleyici testleri |
| `Os_docs/` | planlama belgeleri |

Ayrıntılı mimari, bellek yerleşimi ve kararlar: [`Sistem_Yapısı.md`](Sistem_Yapısı.md).
