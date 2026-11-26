# OS — Sistem Yapısı

Sıfırdan yazılan 64-bit x86 işletim sistemi (bitirme projesi). Eski BIOS ile açılır; yükleyici, kernel ve
kernel'in kütüphanesi tamamen bizim kodumuzdur. Önceki UEFI/gnu-efi sürümü `uefi-son` git etiketinde durur
(yalnızca fikir için bakılır, kod taşınmaz; bu sürüm baştan ve daha sade yazılıyor).

## Hedef platform
| Platform | Mimari | Durum |
|---|---|---|
| **PC / QEMU** | x86_64, eski BIOS (QEMU'nun SeaBIOS'u, makine `pc`) | Aktif |
| Raspberry Pi | aarch64 | **Askıda** — model ve boot yöntemi kararlaştırılmadı; Pi'ye özgü kod yazılmaz |

## Durum
**Her aşama bitince dur, özet ver; kullanıcı onayı olmadan sonraki aşamaya geçme.** Her aşama ayrı commit.

**Bölüm A — Açılış (bootloader, NASM)**
- [ ] Aşama 1: Boot sektörü — BIOS bizi `0x7C00`'e yükler, ekrana yazı (INT 10h), boot imzası; `make`/`make run`/`make test` iskeleti
- [ ] Aşama 2: Diskten okuma — Stage 1, INT 13h (LBA) ile Stage 2'yi okuyup ona atlar
- [ ] Aşama 3: Bilgi toplama (real mode) — A20, E820 bellek haritası, VBE framebuffer → `boot_info` (`0x9000`)
- [ ] Aşama 4: 64-bit'e geçiş — GDT, protected mode, sayfa tabloları (ilk 4 GiB), long mode; seriye `LM`

**Bölüm B — Kernel temeli (C)**
- [ ] Aşama 5: İlk C kernel — `entry.asm`, linker script, düz binary 0x100000'a yüklenir; COM1 seri çıktı, `panic`
- [ ] Aşama 6: Kendi küçük kütüphanemiz — `memset/memcpy/strlen...`, `kprintf`; `boot_info` ve bellek haritasını yazdır
- [ ] Aşama 7: Ekran — framebuffer'a piksel/dikdörtgen, PSF font, yazı konsolu (satır sonu, kaydırma)

**Bölüm C — İşletim sistemi kavramları** (ayrıntı: `Os_docs/.../docs/04`)
- [ ] Aşama 8: GDT, IDT, istisna işleyicileri
- [ ] Aşama 9: PIC + zamanlayıcı (PIT) kesmeleri
- [ ] Aşama 10: Fiziksel bellek yöneticisi
- [ ] Aşama 11: Sanal bellek (kendi sayfa tablolarımız)
- [ ] Aşama 12: Heap (`kmalloc`/`kfree`)
- [ ] Aşama 13: Klavye (PS/2) ve basit komut satırı
- [ ] Aşama 14+: Görevler/zamanlayıcı, kullanıcı modu ve sistem çağrıları, disk/dosya sistemi

Özellikler ihtiyaç doğunca eklenir: ör. UTF-8/Türkçe karakter, ANSI renkleri, `kprintf`'in geniş format desteği
ancak gerçekten kullanılacakları aşamada ve kullanıcı isterse yazılır.

## Açılış akışı
```
BIOS → Stage 1 (0x7C00, 512 B, real mode): diskten Stage 2'yi ve kernel'i okur, Stage 2'ye atlar
     → Stage 2 (0x7E00, real mode): CPU kontrolü, A20, E820, VBE   (BIOS servisleri yalnızca real mode'da var)
               (protected mode): kernel'i 1 MiB'a kopyalar, GDT, sayfa tabloları
               (long mode): PAE + EFER.LME + CR0.PG → RDI = 0x9000 (boot_info) → jmp 0x100000
     → Kernel _start (arch/x86_64/entry.asm): .bss sıfırla, yığın kur → kernel_main(struct boot_info *)
```
- **Disk:** ham imaj `build/os.img` = stage1 (sektör 0) + stage2 (sabit sayıda sektör) + `kernel.bin`; dosya sistemi yok.
  Parça boyutları Makefile'dan `nasm -D...` ile verilir. İmaj en az 1 MiB'a tamamlanır (q35 + SeaBIOS küçük imajı okuyamıyor).
- **Kernel:** ELF değil düz binary (`objcopy -O binary`), `0x100000`'a bağlı; `_start` imajın ilk baytı (`.text.entry`).
  `kernel.elf` yalnızca GDB sembolleri için tutulur.

## Bellek yerleşimi (açılışta, fiziksel)
| Adres | İçerik |
|---|---|
| `0x0000–0x04FF` | IVT + BIOS veri alanı — dokunma |
| `0x1000–0x6FFF` | Bootloader sayfa tabloları (kernel kendininkini kurana kadar) |
| `0x7C00` / `0x7E00` | Stage 1 / Stage 2 (yığın `0x7C00`'den aşağı) |
| `0x9000` | **`boot_info`** (+ E820 listesi) |
| `0x10000–` | Kernel'in geçici yükleme tamponu (real mode'da 1 MiB üstüne doğrudan okunamaz) |
| `0x9FC00–0xFFFFF` | EBDA, video belleği, BIOS ROM — dokunma |
| `0x100000–` | **Kernel** |
Fiziksel bellek yöneticisi alt 1 MiB'ın tamamını "kullanılmaz" sayar.

## `boot_info` sözleşmesi (`include/boot_info.h`)
Bootloader yazar, kernel okur; adres RDI'da. İçerik: `magic`, `version`, framebuffer (taban, boyut, genişlik,
yükseklik, **pitch**, bpp, renk kaydırma/boyut), E820 bellek haritası (**ham**, sırasız/çakışık olabilir —
sıralama/birleştirme kernel'in işi). Asm'deki `BI_*` ofsetleri ile C yapısı `_Static_assert` ile eşleştirilir;
yapı değişirse `version` artar. Kernel BIOS'a veya firmware'e doğrudan bağımlı olmaz, yalnızca bu yapıyı bilir.

## Klasör yapısı (kod geldikçe oluşur)
```
boot/            stage1.asm, stage2.asm
include/         boot_info.h (bootloader ↔ kernel ortak)
kernel/          mimariden bağımsız kernel kodu (+ kernel/include/, kernel/lib/)
arch/x86_64/     x86_64'e özel: entry.asm, linker.ld, port I/O, seri port, ileride GDT/IDT
Os_docs/         geçiş/planlama belgeleri ve referans uygulama (salt okunur kaynak)
build/           derleme çıktıları (git'e girmez)
```
Tek mimari varken `ARCH` değişkeni, `config.mk` gibi çoklu mimari altyapısı **kurulmaz**; Pi kararı gelirse eklenir.
Ama ortak/mimariye özel ayrımı baştan korunur.

## Mimari kararlar
- BIOS + kendi iki aşamalı NASM yükleyicimiz; gerekçe `Os_docs/.../docs/02` §2 ve `docs/09` K1.
- C (freestanding, `-std=c11`) + NASM. Ayrı cross-compiler yok: sistem `gcc` + `ld` + `objcopy`.
- Kernel derleme bayrakları: `-ffreestanding -nostdlib -nostdinc -isystem $(gcc -print-file-name=include)`
  (libc başlığı sızamaz), `-mno-red-zone -mgeneral-regs-only` (kesme kodu yığını/SSE durumunu bozmasın),
  `-fno-stack-protector -fno-pic` (bunlar için çalışma zamanı desteği yok), `-Wall -Wextra`.
  Kernel düşük adreste (`0x100000`) olduğundan varsayılan `-mcmodel=small` yeterli.
  `limits.h` kullanma (sistem başlığını çağırır).
- Monolitik kernel, tek adres alanı; long mode'da bootloader ilk 4 GiB'ı 2 MiB sayfalarla birebir eşler.
- Test: QEMU başsız, seri port logu + `screendump` ekran görüntüsü; GDB + QEMU gdbstub (`hbreak` kullan).

## Taşınabilirlik
- Ortak kernel mantığı (bellek yöneticisi, heap, çizim, veri yapıları) `asm`/port I/O içermez.
- Mimariye özel her şey `arch/x86_64/` altında, küçük bir arayüz başlığının arkasında.
- Sabit genişlikli tipler (`uint64_t`...); `long` boyutuna güvenilmez.
- Seri port (COM1) temel debug kanalıdır.

## Ortam
- **WSL2.** gcc 15.2, binutils 2.46, nasm 3.01, QEMU 10.2.1, gdb 17.1. Gerekenler: `gcc binutils nasm make qemu-system-x86`;
  font gerekince `console-setup-linux` (`/usr/share/consolefonts/Lat15-Terminus16.psf.gz`; Türkçe ğ/ı/İ için Lat15-* veya Uni2-*, Lat2-*'de yok).
- gnu-efi ve OVMF **artık gerekmez**.
- `/dev/kvm` yazılabilir değil (kullanıcı `kvm` grubunda değil) → QEMU TCG ile çalışır. KVM için: `sudo usermod -aG kvm $USER` + WSL'i yeniden başlat.
- QEMU referans değerleri (`pc`, 256M; `Os_docs` referansında ölçülmüş): VBE 1024×768×32, pitch 4096,
  framebuffer `0xFD000000`, R/G/B kaydırma 16/8/0; E820 7 girdi (`q35`'te 9).
- Görsel kontrol: parlak renkler küçük ölçekte beyaz gibi görünür; şüphede PNG piksel değerine bak.

## Raspberry Pi (askıda)
Karar verilirse ayrı bir yükleyici aynı `boot_info`'yu doldurur. Claude yalnızca `build/` altında dosya üretir;
SD karta **kullanıcı** yazar. O zamana kadar Pi'ye özgü kod yazılmaz.
