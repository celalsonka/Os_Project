# Os_Project

Sıfırdan yazılmış 64-bit işletim sistemi (bitirme projesi): x86_64 PC (BIOS) ve Raspberry Pi 4 (aarch64). Hazır
bootloader (GRUB, UEFI, U-Boot) veya libc kullanılmaz: yükleyici, kernel ve kütüphaneler tamamen bu depodaki koddur.
Aynı ortak çekirdek iki mimaride çalışır; fark `arch/<arch>/` altında, `kernel/include/arch.h` arayüzünün arkasında. Amaç, bir işletim sisteminin
açılıştan komut satırına kadar nasıl çalıştığını sade ve okunabilir bir kodla göstermek.

OS'in kendisi (kod, yorumlar, mesajlar) İngilizce; belgeler Türkçe.

## Özellikler
- **Açılış:** kendi iki aşamalı BIOS yükleyicimiz (NASM): A20, E820 bellek haritası, VBE 1024×768×32,
  protected mode → long mode → kernel
- **Kesmeler:** GDT, TSS, IDT, PIC, 100 Hz PIT zamanlayıcı
- **Bellek:** bitmap fiziksel bellek yöneticisi, NX korumalı sayfalama, program başına ayrı adres alanı, heap
- **Görevler:** kesintili round-robin zamanlayıcı, uyku, `spawn`/`wait`, arka plan programları
- **Kullanıcı modu:** halka 3, `int 0x80` sistem çağrıları; hatalı program yalnızca kendisi sonlanır
- **Donanım:** framebuffer metin konsolu, PSF fontlar, Türkçe Q klavye (PS/2 ve **USB**: xHCI + HID), COM1 seri port,
  ATA PIO disk; Pi'de PL011 UART (konsol + klavye), GIC-400, generic timer, mailbox/HDMI, SD kart, UART zincirleme yükleyici
- **Dosya sistemi:** FAT16 (salt okunur sistem bölümü + kalıcı, yazılabilir kullanıcı diski)
- **OS içinde C:** satır editörü (`edit`) ve C alt kümesini doğrudan makine koduna (x86-64 / AArch64) çeviren derleyici (`cc`)
- **Kelime işlemci:** `word` — A4 sayfa görünümü, kalın/eğik/altı çizili, boy, hizalama, kopyala/yapıştır, geri al, bul;
  Microsoft Word'ün de açtığı RTF dosyaları (kılavuzu: `word guide.rtf`)
- **Komut satırı:** `help ls cat rm cp run ps kill mem font uptime ...`; sonuna `&` arka planda çalıştırır

## Kurulum ve çalıştırma
Gerekenler (Linux / WSL2):
```
sudo apt install gcc binutils nasm make qemu-system-x86 dosfstools mtools console-setup-linux \
                 gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu qemu-system-arm
```

| Komut | Ne yapar |
|---|---|
| `make` / `make ARCH=aarch64` | derler: `build/x86_64/os.img` / `build/aarch64/kernel8.img` + `sd.img` |
| `make run` / `make ARCH=aarch64 run` | QEMU'da pencereli açar (Pi: QEMU `raspi4b`, klavye = terminal) |
| `USB=1 make run` | x86, yalnızca USB klavye ile |
| `make test` | derleyici testleri + **iki mimaride** QEMU'da uçtan uca test (`build/<arch>/screen*.png`) |
| `make ARCH=aarch64 sdcard` | gerçek Pi 4 için kart imajı `build/aarch64/sdcard.img` (adımlar `Sistem_Yapısı.md`) |
| `make reset-disk` | kalıcı kullanıcı diskini (`user.img`) ilk haline döndürür |
| `make clean` | `build/` klasörünü siler |

OS açıldıktan sonra örnek: `ls`, `hello`, `counter &`, `ps`, `edit test.c`, `test.c` (derle + çalıştır), `word mektup.rtf`.

## Açılış akışı
```
BIOS → Stage 1 (0x7C00): diskten Stage 2'yi ve kernel'i okur
     → Stage 2: CPU kontrolü, A20, E820, VBE → protected mode → geçici sayfa tabloları → long mode
     → kernel (0x100000): GDT/IDT, PIC/PIT, bellek, sayfalama, heap, görevler, dosya sistemi → komut satırı
Pi 4: GPU firmware'i → kernel8.img (0x80000, EL2) → EL1 → mailbox'tan boot_info → aynı kernel_main
```

## Dizinler
| Dizin | İçerik |
|---|---|
| `boot/` | Stage 1 ve Stage 2 yükleyici |
| `arch/x86_64/` | x86 kodu: kesmeler, sayfalama, bağlam değişimi, ATA disk, PS/2 klavye, PCI, seri port |
| `arch/aarch64/` | Pi 4 kodu: istisnalar, GIC, zamanlayıcı, sayfalama, mailbox, SD kart, UART, zincirleme yükleyici |
| `kernel/` | ortak kernel: bellek, görevler, programlar, tty, FAT16, komut satırı, konsol |
| `include/` | sözleşmeler: `boot_info.h`, `syscall.h`, `exe.h` |
| `user/` | kullanıcı programları ve C derleyicisi (`cc.c`) |
| `fs/` | disklere konan dosyalar (libc, örnek C programları) |
| `tests/` | derleyici testleri |
| `Os_docs/` | planlama belgeleri |

Ayrıntılı mimari, bellek yerleşimi ve kararlar: [`Sistem_Yapısı.md`](Sistem_Yapısı.md).
