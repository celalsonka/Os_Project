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
Aşamalara esnek bakılıyor: kullanıcı birkaç aşamayı tek seferde isteyebilir. Yine de her iş paketi
bitince dur, özet ver ve onay bekle. Her paket ayrı commit.

**Yapıldı** (2026-11-26, tek paket olarak; `make test` geçiyor, ekran görüntüleri kontrol edildi)
- [x] Açılış: boot sektörü (INT 13h LBA okuma) → Stage 2 (CPU kontrolü, A20, E820, VBE 1024x768x32)
      → protected mode → sayfa tabloları (ilk 4 GiB, 2 MiB sayfa) → long mode → kernel (`0x100000`)
- [x] Kernel temeli: `entry.asm` (.bss sıfırlama, 16 KiB yığın), düz binary, COM1 seri port, `panic`/`kassert`
- [x] Kendi kütüphanemiz: string, UTF-8, `kprintf`/`ksnprintf`; açılışta selftest (26 test)
- [x] Ekran: framebuffer çizimi, PSF1/PSF2 font okuyucu, metin konsolu (UTF-8, Türkçe, 16 renk, kaydırma, imleç)
- [x] Klavye: PS/2 **yoklama ile** (kesme yok), Türkçe Q düzeni (Shift, AltGr, Caps Lock)
- [x] Komut satırı: `yardim`, `temizle`, `yaz`, `bellek`, `ekran`, `font`
- [x] Font değişimi: 5 gömülü font (`terminus16` varsayılan, `terminus24`, `terminus32`, `vga16`, `vga8`); `font <ad>`

**Sıradaki** (ayrıntı: `Os_docs/os-gecis-paketi/docs/04`; sıra esnek)
- [ ] GDT, IDT, istisna işleyicileri
- [ ] PIC + zamanlayıcı (PIT); klavyeyi yoklamadan kesmeye (IRQ1) geçirmek
- [ ] Fiziksel bellek yöneticisi (E820'yi sırala/birleştir, ACPI ek öznitelik bitini denetle)
- [ ] Sanal bellek (kendi sayfa tablolarımız; framebuffer önbelleksiz eşlenmeli)
- [ ] Heap (`kmalloc`/`kfree`)
- [ ] Görevler/zamanlayıcı, kullanıcı modu ve sistem çağrıları, disk/dosya sistemi

Yeni özellik yalnızca gerçekten kullanılacağı zaman eklenir (ör. ANSI renk kodları, `kprintf` hassasiyeti `%.Ns` şu an yok).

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

## Dosya haritası
```
boot/stage1.asm         boot sektörü: Stage 2 ve kernel'i diskten okur
boot/stage2.asm         A20, E820, VBE → boot_info; protected → long mode; kernel'e atlar
include/boot_info.h     bootloader ↔ kernel sözleşmesi
arch/x86_64/            entry.asm (_start, arch_halt), linker.ld, io.h (inb/outb),
                        serial.c (COM1), keyboard.c (PS/2 + Türkçe Q)
kernel/include/arch.h   ortak kodun mimariden istediği her şey (seri, klavye, durdur)
kernel/main.c           kernel_main: sıra ve _Static_assert'ler
kernel/console.c        çıkış dağıtıcı: seri + ekran
kernel/fb.c             framebuffer: renk, dikdörtgen, 1-bit resim çizimi
kernel/font.c           gömülü PSF fontlar, kod noktası → glif tablosu, font_select
kernel/fbcon.c          metin konsolu: hücre ızgarası, kaydırma, imleç, renk
kernel/shell.c          komut satırı: satır okuma (UTF-8 silme), komut tablosu
kernel/memmap.c         E820 haritasını yazdırır
kernel/panic.c          panic(); kernel/selftest.c açılış testleri
kernel/lib/             string.c, utf8.c, kprintf.c (libc yerine)
Os_docs/                planlama belgeleri ve referans uygulama (salt okunur kaynak)
build/                  derleme çıktıları (git'e girmez): os.img, kernel.elf (GDB), fonts/, serial.log, screen*.png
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
- Klavye şimdilik yoklama (polling) ile okunur; kesmeler gelince IRQ1'e geçer. PS/2 denetleyicisi BIOS'un kurduğu
  haliyle (set 1'e çeviri açık) kullanılır.
- Fontlar derlemede `/usr/share/consolefonts`'tan açılıp `.incbin` ile gömülür; dosya sistemi gerekmez.
- Test: QEMU başsız, seri port logu + `screendump` ekran görüntüsü; GDB + QEMU gdbstub (`hbreak` kullan).
- `make test` (`run.sh --test`): açılışta `Kernel hazir` bekler, monitörden `sendkey` ile Türkçe Q tuşları gönderir
  (ğüşıöç, Shift, AltGr+Q=@, Caps Lock, Backspace), `font terminus32` + kaydırmayı sınar; `build/screen.png` ve
  `build/screen2.png`'yi **açıp bak**. `sendkey` adları ABD düzenindeki fiziksel tuşlardır (ör. `semicolon` = ş, `i` = ı, `apostrophe` = i).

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
- QEMU ölçümleri (`pc`, 256M, 2026-11-26): VBE 1024×768×32, pitch 4096, framebuffer `0xFD000000`; E820 7 bölge,
  255 MiB kullanılabilir; `-machine q35`'te de açılıyor (9 bölge). Kernel ≈ 60 KiB (119 sektör; sınır ≈ 575 KiB).
- Görsel kontrol: parlak renkler küçük ölçekte beyaz gibi görünür; şüphede PNG piksel değerine bak.

## Raspberry Pi (askıda)
Karar verilirse ayrı bir yükleyici aynı `boot_info`'yu doldurur. Claude yalnızca `build/` altında dosya üretir;
SD karta **kullanıcı** yazar. O zamana kadar Pi'ye özgü kod yazılmaz.
