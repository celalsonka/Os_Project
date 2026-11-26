# OS — Sistem Yapısı

Sıfırdan yazılan, 64-bit bir işletim sistemi (bitirme projesi). Amaç öğrenmek ve **işletim sistemi adımlarını anlaşılır göstermek**:
koddaki önemli satırlara **Türkçe açıklayıcı yorum** eklenir. Hazır bootloader/framework/kütüphane (UEFI/gnu-efi, GRUB, Limine, Multiboot, libc) **kullanılmaz**.

## Hedef platform
| Platform | Mimari | Amaç | Durum |
|---|---|---|---|
| **PC / QEMU** | x86_64, **eski BIOS** (SeaBIOS) | Geliştirme, test, GDB ile debug | Aktif |
| Raspberry Pi | aarch64 | Gerçek donanım | **Askıda** (model ve boot yöntemi kararlaştırılmadı; Pi'ye özgü kod yazılmaz) |

Pi'ye taşınabilirlik için ortak kernel kodu mimariden bağımsız tutulur (aşağıdaki kurallar).

## Durum

**UEFI → BIOS geçişi** (ayrıntı: `docs/01-gecis-plani.md`; teknik: `docs/02-boot-sureci.md`)
- [ ] G0 Hazırlık (tag `uefi-son`, dal `bios-gecis`)
- [ ] G1 Boot sektörü ve diskten yükleme
- [ ] G2 Stage 2: A20, E820 bellek haritası, VBE framebuffer
- [ ] G3 Protected mode → long mode
- [ ] G4 Kernel düz binary olarak yükleniyor, `boot_info` v2
- [ ] G5 UEFI kalıntıları temizlendi, dokümantasyon güncel

**Kernel aşamaları** (sonraki özellikler: `docs/04-gelistirme-yol-haritasi.md`)
- [x] Aşama 0-2: (UEFI ile yapıldı; yerini G1-G4 aldı) açılış, bellek haritası, framebuffer, kernel'e devir
- [x] Aşama 3: Freestanding C kernel ortamı (libc yok); ortak kod / mimariye özel kod ayrımı
- [x] Aşama 4: Framebuffer üzerinden yazı yazma (Türkçe, renkler, kaydırma)
- [ ] Aşama 5: GDT, IDT, istisna işleyicileri
- [ ] Aşama 6: PIC + zamanlayıcı (PIT) kesmeleri
- [ ] Aşama 7: Fiziksel bellek yöneticisi
- [ ] Aşama 8: Sanal bellek (kendi sayfa tabloları)
- [ ] Aşama 9: Heap (`kmalloc`)
- [ ] Aşama 10: Klavye (PS/2) ve basit komut satırı
- [ ] Aşama 11+: Görevler/zamanlayıcı, kullanıcı modu, sistem çağrıları, disk/dosya sistemi (`docs/04`)

**Her aşama bitince dur, özet ver ve kullanıcı onayı olmadan sonraki aşamaya geçme.**

## Açılış akışı (özet; ayrıntı `docs/02`)
```
BIOS → Stage 1 (0x7C00, 512 B, real mode): diskten Stage 2'yi ve kernel'i okur
     → Stage 2 (0x7E00, real mode): CPU kontrolü, A20, E820 bellek haritası, VBE framebuffer
                (protected mode): kernel'i 1 MiB'a kopyalar, GDT, sayfa tabloları (ilk 4 GiB birebir)
                (long mode): PAE + EFER.LME + CR0.PG → RDI = boot_info → jmp 0x100000
     → Kernel _start (arch/x86_64/entry.asm) → kernel_main(struct boot_info *)
```
- Disk: ham imaj `build/x86_64/os.img` = stage1 (sektör 0) + stage2 (4 sektör) + `kernel.bin`; dosya sistemi yok.
- Kernel: ELF değil **düz binary**, `0x100000`'a bağlı; `_start` imajın ilk baytı (`.text.entry`).
- Ham imaj en az 1 MiB (q35 + SeaBIOS tuzağı, `docs/02` §10).

## Bellek yerleşimi (açılışta, fiziksel)
| Adres | İçerik |
|---|---|
| `0x1000–0x6FFF` | Bootloader sayfa tabloları (kernel kendininkini kurana kadar) |
| `0x7C00` / `0x7E00` | Stage 1 / Stage 2 |
| `0x9000` | **`boot_info`** (+ E820 listesi) |
| `0x10000–` | Kernel'in geçici yükleme tamponu |
| `0x100000–` | **Kernel** |
Fiziksel bellek yöneticisi alt 1 MiB'ın tamamını "kullanılmaz" sayar.

## `boot_info` sözleşmesi (`include/boot_info.h`, sürüm 2)
Bootloader yazar, kernel okurlar; RDI = adres (`0x9000`). İçerik: `magic`, `version`, framebuffer (taban, boyut, genişlik, yükseklik, **pitch**, bpp, renk kaydırma/boyut), E820 bellek haritası (ham, sırasız olabilir).
Bayt ofsetleri `boot/stage2.asm`'deki `BI_*` sabitleriyle aynı olmalı; `kernel/main.c`'deki `_Static_assert`'ler bunu denetler. Değişirse `BOOT_INFO_VERSION` artırılır.

## Klasör yapısı
```
boot/               stage1.asm (boot sektörü), stage2.asm (real→protected→long mode)
include/            Bootloader ile kernel'in ortak başlığı (boot_info.h)
kernel/             Mimariden bağımsız kernel kodu
kernel/include/     Kernel başlıkları (arch.h = mimari arayüzü, kprintf.h, string.h ...)
kernel/lib/         libc yerine kendi kütüphanemiz (string, kprintf, utf8)
arch/x86_64/        x86_64'e özel kod (entry.asm, linker.ld, serial.c, cpu.c, x86_64.h, config.mk)
docs/               01 geçiş planı · 02 boot rehberi · 03 kaynaklar · 04 yol haritası · 05 hata ayıklama · 06 sadelik
                    07 iyi projelerden çıkarımlar · 08 yöntemler · 09 karar günlüğü (07-09: devam için)
docs/asamalar/      Aşama notları (tez ham maddesi; aşama bitince, onayla yazılır)
referans/           Geçişin test edilmiş referans uygulaması (geçiş bitince silinebilir)
build/<mimari>/     Derleme çıktıları (git'e girmez)
```
`ARCH` değişkeniyle mimari seçilir (varsayılan `x86_64`); mimariye özel ayarlar `arch/<mimari>/config.mk`'tedir.

## Mimari kararlar
- **BIOS + kendi 2 aşamalı yükleyici** (NASM). UEFI, GRUB, Multiboot, Limine yok; gerekçe `docs/02` §2.
- Kernel dili: C (freestanding, `-std=c11`) + NASM. Ayrı cross-compiler yok, sistem `gcc` + `ld` + `objcopy`.
- 64-bit long mode; bootloader ilk 4 GiB'ı 2 MiB sayfalarla birebir eşler; kernel Aşama 8'de kendi tablolarını kurar.
- Bellek haritası: BIOS E820 listesi **dönüştürülmeden** `boot_info`'ya girer; sıralama/birleştirme fiziksel bellek yöneticisinin işidir.
- Test: QEMU (SeaBIOS, makine `pc`), seri port logu, ekran görüntüsü; hata ayıklama GDB + QEMU gdbstub.

## Taşınabilirlik kuralları
- Ortak kernel mantığı (bellek yöneticisi, heap, yazı çizimi, veri yapıları) mimariden bağımsız C ile yazılır; `asm`, port I/O, özel register erişimi buraya girmez.
- Mimariye özel her şey (giriş kodu, kesmeler, sayfa tabloları, port I/O, MMIO) `arch/<mimari>/` altında, `kernel/include/arch.h` arayüzünün arkasında durur.
- Bootloader kernel'e **platformdan bağımsız** `boot_info` verir; kernel firmware'e (BIOS çağrısı vb.) doğrudan bağımlı olmaz.
- Sabit genişlikli tipler (`uint64_t` vb.); `long` boyutuna veya x86'ya özgü davranışa güvenilmez.
- Seri port çıktısı (x86_64: COM1) temel debug kanalıdır.

## Kernel ortak kısmı (değişmeyen, çalışan parçalar)
- `main.c` (`kernel_main`), `console.c` (çıkış dağıtıcı: seri + fbcon), `panic.c` (`panic()`/`kassert()`), `fb.c` (framebuffer çizimi), `selftest.c` (açılışta kprintf/string/utf8/font testleri; başarısızsa panic), `lib/string.c`, `lib/kprintf.c`, `lib/utf8.c`.
- Ekran konsolu: `font.c` (PSF1/PSF2 ayrıştırıcı, Unicode→glif, yedek glif U+FFFD/'?'), `font_data.c` (fontu `.incbin` ile gömer), `fbcon.c` (hücre ızgarası; UTF-8, `\n \r \t \b`, kaydırma, ANSI SGR renkleri 30-37/40-47/90-97/100-107/0/1/22/39/49). Statik sınır 256×128 hücre; imleç henüz çizilmiyor.
- Font: `FONT_SRC` (varsayılan `/usr/share/consolefonts/Lat15-Terminus16.psf.gz`, `console-setup-linux` paketi; Terminus = SIL OFL 1.1). Derlemede `build/<mimari>/font.psf`'e açılır. Lat2-* fontlarında ğ/ı/İ yok; Türkçe için Lat15-* veya Uni2-*.
- **libc yok kuralı derleyiciyle zorlanır:** kernel `-nostdinc -isystem $(gcc -print-file-name=include)` ile derlenir; yalnızca stdint/stddef/stdarg/stdbool kullanılır; `limits.h` kullanma.
- `kprintf` formatı: `%[-0#][genişlik|*][.hassasiyet|.*][hh|h|l|ll|z][d i u x X o c s p %]`; `format(printf)` özniteliğiyle gcc tip denetimi yapar. `%p` = `0x` + 16 basamak.
- Parlak renkler (55FFFF vb.) küçük ölçekte beyaz gibi görünür; şüphede PNG'deki piksel değerlerine bak.

## Ortam
- **WSL2**. gcc 15.2, binutils 2.46, nasm 3.01, QEMU 10.2.1, gdb 17.1.
- Artık **gerekmeyenler:** gnu-efi, OVMF. Gerekenler: `gcc`, `binutils`, `nasm`, `make`, `qemu-system-x86`, `console-setup-linux` (font), `gdb` (isteğe bağlı).
- `/dev/kvm` yazılabilirse `run.sh` KVM kullanır, değilse TCG. (Kullanıcı `kvm` grubunda değilse: `sudo usermod -aG kvm $USER` + WSL'i yeniden başlat.)
- `sudo` şifresi girilemez; eksik paket olursa kurulum komutunu kullanıcıya ver.
- QEMU referans değerleri (makine `pc`, 256M): VBE 1024×768×32, pitch 4096, framebuffer `0xFD000000`, R/G/B kaydırma 16/8/0; E820 7 girdi (`q35`'te 9), ≈254,9 MiB kullanılabilir (1 MiB üstü); açılış ≈1 sn.

## Komutlar
- `make` — kernel + imajı derler · `make run` — pencereli çalıştırır · `make test` — başsız çalıştırır, seri logda `Kernel: Asama 4 tamamlandi` arar ve `build/x86_64/screen.png` alır · `make clean`
- Hata ayıklama komutları: `docs/05-hata-ayiklama.md`

## Raspberry Pi (askıda)
Karar verilirse ayrı bir yükleyici aynı `boot_info`'yu dolduracak (gerekirse sürüm 3'te `dtb` alanı eklenir). Claude yalnızca `build/` altında SD karta kopyalanacak dosyaları üretir; SD kartı **kullanıcı** yazar. O zamana kadar Pi'ye özgü kod yazılmaz.
