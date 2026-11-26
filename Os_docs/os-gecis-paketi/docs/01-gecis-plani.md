# 01 — Geçiş planı: UEFI (gnu-efi) → BIOS + kendi yükleyicimiz

Bu belge **ne yapılacağını ve hangi sırayla** anlatır. *Neden öyle* ve teknik ayrıntı için `docs/02-boot-sureci.md`.
Çalışan, test edilmiş bir uygulama `referans/` klasöründedir (bkz. §6).

## 1. Hedef ve kapsam

**Hedef:** UEFI/gnu-efi tamamen kalkar, yerine başka kütüphane gelmez. Sistem kendi yazdığımız küçük bir
yükleyiciyle açılır; her açılış adımı kodda görünür ve açıklanabilir olur.

| | Önce | Sonra |
|---|---|---|
| Firmware | UEFI (OVMF) | BIOS (QEMU'nun varsayılan SeaBIOS'u; ayrı dosya yok) |
| Yükleyici | `boot/uefi/main.c` (C, gnu-efi, 545 satır) + `elf.h` | `boot/stage1.asm` + `boot/stage2.asm` (NASM) |
| Yükleyici biçimi | PE32+ `BOOTX64.EFI` (objcopy ile dönüştürülür, MS ABI) | Düz ikili; PE/ELF dönüşümü yok |
| Kernel biçimi | ELF, yükleyici ayrıştırır | Düz binary (`objcopy -O binary`), `0x100000`'a kopyalanır |
| Disk | Klasör → sanal FAT (ESP) | Ham imaj `build/x86_64/os.img` (dosya sistemi yok) |
| Bellek haritası | UEFI `GetMemoryMap` + dönüştürme | BIOS E820 listesi **olduğu gibi** `boot_info`'ya |
| Framebuffer | UEFI GOP | VBE (INT 10h) |
| Bağımlılıklar | gnu-efi, OVMF, MS-ABI bayrakları, PE objcopy | `nasm` (zaten kurulu) |

**Değişmeyenler:** kernel'in ortak kısmı (`kernel/*`, `kernel/lib/*`: kprintf, string, utf8, font, fb, fbcon, panic, selftest),
seri port, `arch/` ayrımı, 64-bit long mode kernel'i, Türkçe yorum kuralı.

**Kapsam dışı (şimdi yapma):** UEFI desteğini "ikinci seçenek" olarak tutmak, GRUB/Multiboot, FAT/dosya sistemi,
ELF yükleyici, ACPI ayrıştırma, birden fazla ekran çözünürlüğü, gerçek donanım testi, Raspberry Pi.

## 2. Bitti sayılma ölçütleri (hepsi sağlanmalı)

1. `make clean && make test` → **BAŞARILI**, `build/x86_64/serial.log` içinde `Kernel: Asama 4 tamamlandi`.
2. Seri logda `selftest: 85/85 basarili`.
3. `build/x86_64/screen.png` **açılıp bakıldı**: başlık, Türkçe karakterler (`çÇ ğĞ ıİ öÖ şŞ üÜ`), kutu karakterleri, 16 renk, bellek haritası görünüyor.
4. Kod ve derleme dosyalarında UEFI izi yok:
   `grep -rniE "uefi|ovmf|gnu-efi|bootx64|\befi\b|efi_|\bgop\b" boot kernel arch include Makefile run.sh` → **boş** (çıkış kodu 1). (Basit `efi` araması `define`, `prefix` gibi sözcüklerde yanlış eşleşir; bu yüzden sözcük sınırlı desen kullanılır.)
5. `boot/uefi/` silinmiş; `Makefile`'da `EFI_*`, `BOOT_*`, `OBJCOPY_FLAGS`, `-DGNU_EFI_USE_MS_ABI` yok; `run.sh`'de OVMF yok.
6. `-machine q35` ile de açılıyor (§ G5'teki komut).
7. `Sistem_Yapısı.md` ve `CLAUDE.md` yeni mimariyi anlatıyor, geçiş kutuları işaretli.
8. Her aşama ayrı bir git commit'i; kullanıcı her aşamayı onayladı.

## 3. Çalışma kuralları (bu geçiş için)

- **Aşama aşama ilerle.** Her aşamanın sonunda dur: ne yaptığını **öğrenci seviyesinde** anlat (hangi kavram, neden), doğrulama çıktısını göster, kullanıcının onayını bekle.
- `referans/` içindeki kodu **topluca kopyalama.** Önce ilgili aşamanın kavramını açıkla, kodu aşama aşama yaz/ekle. Referans, kendi sonucunu karşılaştırmak ve takıldığında bakmak içindir.
- Her aşama sonunda `make test` çalışmıyorsa **bir sonraki aşamaya geçme**; nedenini loglardan bul (`docs/05-hata-ayiklama.md`). Tahminle düzeltme yok.
- Eski kod ancak yeni yol çalıştıktan sonra silinir (G5).
- Kod yorumları Türkçe ve "neden" odaklı; ilk geçen kavramlar (A20, GDT, PAE, E820...) 1-2 cümleyle açıklanır.

## 4. Aşamalar

### G0 — Hazırlık (kod değişmez)
**Yap**
- `git status` temiz mi? Değilse kullanıcıya sor.
- Geri dönüş noktası: `git tag uefi-son` ve `git checkout -b bios-gecis`.
- Araçlar: `nasm -v`, `qemu-system-x86_64 --version`, `gdb --version`, `gcc --version`. (WSL2'de hepsi kurulu; **yeni paket gerekmez**. Eksik varsa kurulum komutunu kullanıcıya ver — sudo şifresi girilemez.)
- Mevcut durumu kaydet: `make clean && make test` hâlâ UEFI ile geçiyor mu? (Geçmiyorsa geçişe başlama, kullanıcıya bildir.)
- `docs/`, `referans/`, yeni `CLAUDE.md` ve `Sistem_Yapısı.md` proje köküne yerleştirildi mi kontrol et.

**Doğrulama:** `git tag` içinde `uefi-son` var; `bios-gecis` dalındasın.
**Dur ve anlat:** Plan özeti (G1-G5), neden BIOS (`docs/02` §2), geri dönüş yolu.

### G1 — Boot sektörü ve diskten yükleme
**Kavram:** BIOS açılışı, real mode, `0x7C00`, boot imzası, INT 13h ile LBA disk okuma.
**Yap**
- `boot/stage1.asm` yaz (`docs/02` §6): segmentler/yığın, `read_sectors`, `puts`, imza.
- Geçici `boot/stage2.asm`: yalnızca `S2` yazdırıp duran küçük bir kod (+ `times STAGE2_SECTORS*512-($-$$) db 0`).
- Makefile'a **ek** bir geçici hedef koy (`make bios-test`); eski UEFI hedeflerine **dokunma** — eski sistem G4'e kadar çalışır kalmalı (geri dönüş güvenliği). Hedef: `nasm -f bin -DSTAGE2_SECTORS=4 -DKERNEL_SECTORS=1` ile iki dosyayı derle, `cat` ile birleştir, `truncate -s %1M`. (Kernel henüz yüklenmiyor; `KERNEL_SECTORS=1` yer tutucudur.)

**Doğrulama:** `qemu-system-x86_64 -drive format=raw,file=<geçici imaj> -net none` açılır, ekranda `S1 S2` yazar.
Başsız doğrulama: QEMU monitöründen `screendump x.png -f png` al ve **aç**.
Disassembly kontrolü: `objdump -D -b binary -m i8086 --adjust-vma=0x7c00 build/x86_64/stage1.bin`.
**Çıkış:** `S1 S2` görünüyor; stage1 ≤ 510 bayt (NASM hata vermiyor).
**Commit:** `G1: BIOS boot sektörü, diskten Stage 2 yükleme`

### G2 — Stage 2: bilgi toplama (real mode)
**Kavram:** BIOS servisleri yalnızca real mode'da çalışır; A20; bellek haritası (E820); VBE ve doğrusal framebuffer.
**Yap** (`docs/02` §7.1-7.4): `check_cpu`, `enable_a20`, `detect_memory`, `set_video_mode`; `boot_info` başlığını (`magic`, `version=2`) `0x9000`'a yaz; alanları `BI_*` ofsetleriyle doldur.
`include/boot_info.h`'a **henüz dokunma** (eski UEFI yükleyici onu kullanıyor; sürüm 2 güncellemesi G4'te). Asm tarafında `BI_*` ofsetleri `docs/02` §8'deki tabloyla yazılır.
**Bu aşamada Stage 2 bilgiyi topladıktan sonra `hlt` ile dursun** (protected mode'a geçme).

**Doğrulama** (kernel olmadan, QEMU monitöründen fiziksel belleği oku — doğrulandı):
```
xp /10gx 0x9000
```
Beklenen çıktı (QEMU varsayılan `pc`, 256M; referans uygulamada **gerçekten alındı**):
```
0000000000009000: 0x4f464e49544f4f42 0x0000000000000002   ← magic "BOOTINFO", sürüm 2
0000000000009010: 0x00000000fd000000 0x0000000000300000   ← fb.base, fb.size (4096*768)
0000000000009020: 0x0000030000000400 0x0000002000001000   ← yükseklik 0x300 | genişlik 0x400 ; bpp 0x20 | pitch 0x1000
0000000000009030: 0x0000080008080810 0x0000000000000007   ← renk kaydırma/boyutları (kırmızı 16/8, yeşil 8/8, mavi 0/8) ; bölge sayısı = 7
0000000000009040: 0x0000000000000000 0x000000000009fc00   ← 1. E820 girdisi: taban 0, uzunluk 0x9fc00 (639 KiB)
0000000000009050: 0x0000000100000001 ...                  ← ... tür 1 (kullanılabilir), ek öznitelik 1
```
(Yapı alanları 32-bit olduğundan monitör iki alanı tek 64-bit sözcükte gösterir: düşük yarı önce gelen alandır. `-machine q35`'te bölge sayısı **9**'dur; bu normaldir.)
**Dur ve anlat:** E820 neden "ham liste"; 0 uzunluklu/sırasız girdi tuzakları; VBE'de pitch ≠ genişlik×4.
**Commit:** `G2: A20, E820 bellek haritası ve VBE framebuffer (boot_info v2)`

### G3 — Protected mode → long mode
**Kavram:** GDT, segment seçicileri, CR0.PE, sayfalama yapısı (PML4/PDPT/PD), PAE, EFER.LME, far jump.
**Yap** (`docs/02` §7.5-7.9): GDT, protected mode geçişi, kernel kopyalama (şimdilik yok say), sayfa tabloları (4 GiB / 2 MiB sayfa), long mode geçişi.
Kernel'e **henüz atlama.** Son 64-bit kodda seri porta iki harf yaz ve dur:
```nasm
mov dx, 0x3F8   ; COM1
mov al, 'L'
out dx, al
mov al, 'M'
out dx, al
.stop: hlt
       jmp .stop
```
**Doğrulama:** `-serial file:serial.log` ile çalıştır; log'da **`LM`** görünür (doğrulandı). Görünmezse: `-d int,cpu_reset -no-reboot -D q.log` (triple fault, `docs/05`).
**Çıkış:** `LM` görüldü.
**Commit:** `G3: protected mode, sayfa tabloları ve long mode geçişi`

### G4 — Kernel'i düz binary olarak yükle
**Kavram:** Bootloader ile kernel arasındaki sözleşme; linker script; ELF yerine düz ikili; `.bss`.
**Yap**
- `include/boot_info.h`: sürüm 2'ye güncelle (`docs/02` §8; E820 uyumlu `mem_type`, `acpi_attr`, kaldırılan alanlar).
- `arch/x86_64/entry.asm`: `section .text` → `section .text.entry`; eski UEFI yorumlarını güncelle.
- `arch/x86_64/linker.ld`: `PHDRS` bloğunu ve `:text/:rodata/:data` etiketlerini kaldır; `.text : { *(.text.entry) *(.text .text.*) }`.
- `kernel/main.c`: `mem_type_name`'i yeni enum'a uydur; `acpi_rsdp` satırını kaldır; `_Static_assert` denetimlerini ekle (`referans/kernel/main.c`); başlıktan "UEFI OS" ifadesini çıkar.
- `Makefile`: UEFI/gnu-efi bölümünü çıkar (artık derlenmeyen `boot/uefi/` G5'te silinir); `kernel.elf` → `kernel.bin` (`objcopy -O binary`); `KERNEL_SECTORS`'u `stat` ile hesapla; imaj = `stage1.bin + stage2.bin + kernel.bin`, 1 MiB'a tamamla; G1'deki geçici hedefi bununla değiştir.
- `run.sh`: OVMF satırlarını sil; `-drive format=raw,file=build/x86_64/os.img` kullan; `-machine q35` kaldır (varsayılan `pc`).
- Stage 2'de G3'teki `LM` yazdıran kodu kaldırıp `RDI=0x9000; jmp 0x100000` koy.

**Doğrulama:** `make test` → **BAŞARILI**; `selftest: 85/85`; `screen.png` aç ve bak.
`nm build/x86_64/kernel.elf | grep -w _start` → `0000000000100000`. (`_start` 0x100000'da değilse atlama yanlış yere gider.)
GDB: `hbreak kernel_main` + `continue` → `rdi = 0x9000` (doğrulandı, `docs/05`).
**Dur ve anlat:** Neden düz binary; neden `_start` ilk bayt; `.bss` neden elle sıfırlanıyor; `boot_info` sözleşmesi.
**Commit:** `G4: kernel düz binary olarak yükleniyor, boot_info v2`

### G5 — Temizlik ve dokümantasyon
**Yap**
- `git rm -r boot/uefi`; `arch/x86_64/config.mk`'den `EFI_*` değişkenleri; `Makefile`'dan kalan EFI/BOOT_* bölümleri; `.gitignore` kontrol.
- §2 madde 4'teki `grep` boş dönene kadar kalıntıları temizle (kalıntı kodda ise sil, yorumda ise güncelle).
- `Sistem_Yapısı.md` (yeni sürüm zaten pakette): geçiş kutularını işaretle, gerçek ölçümleri (satır sayısı, kernel boyutu) güncelle.
- `CLAUDE.md` güncel mi kontrol et.
- Tam doğrulama: `make clean && make test`; ayrıca iki makine tipi:
  ```
  qemu-system-x86_64 -machine q35 -m 256M -drive format=raw,file=build/x86_64/os.img -net none
  qemu-system-x86_64 -m 256M -drive format=raw,file=build/x86_64/os.img -net none
  ```
- `git tag bios-ilk` (isteğe bağlı) ve dalı birleştirmeyi **kullanıcıya sor** (kendin birleştirme).
**Dur ve özetle:** Kod satırı karşılaştırması (yükleyici ≈385 → ≈374 yorumsuz satır: **neredeyse aynı; kazanç anlaşılırlık/bağımsızlık**; ölçüm komutu `docs/06` §6), kalan kısıtlar (`docs/02` §10), sıradaki aşama (Aşama 5, `docs/04`).
**Commit:** `G5: UEFI kalıntıları temizlendi, dokümantasyon güncellendi`

## 5. Dosya bazında değişiklik özeti

| Dosya | İşlem |
|---|---|
| `boot/uefi/main.c`, `boot/uefi/elf.h` | **Sil** (G5) |
| `boot/stage1.asm`, `boot/stage2.asm` | **Ekle** (G1-G4) |
| `include/boot_info.h` | Sürüm 2: E820 uyumlu `mem_type`, `acpi_attr`; `acpi_rsdp/dtb/kernel_phys_*` ve UEFI tipleri çıkar |
| `arch/x86_64/entry.asm` | `.text.entry` bölümü, yorumlar |
| `arch/x86_64/linker.ld` | `PHDRS` yok, `.text.entry` en başta |
| `arch/x86_64/config.mk` | `EFI_*` değişkenleri çıkar |
| `kernel/main.c` | Yeni `mem_type`, `_Static_assert`'ler, başlık metni |
| `Makefile` | UEFI/gnu-efi bölümü gider; `kernel.bin`, `stage*.bin`, `os.img` hedefleri |
| `run.sh` | OVMF yok; ham imaj; varsayılan makine |
| `Sistem_Yapısı.md`, `CLAUDE.md` | Yeni sürüm (pakette hazır) |
| `kernel/*` (diğerleri), `kernel/lib/*` | **Değişmez** |

## 6. `referans/` klasörü nasıl kullanılır

- İçindeki dosyalar proje köküyle **aynı yol hiyerarşisinde**dir ve `make test` ile **çalıştığı doğrulanmıştır**
  (QEMU 8.2 + SeaBIOS 1.16; `pc`, `q35`, `-cpu max`).
- Amaç: (1) doğru olanı bilmek, (2) kendi yazdığını karşılaştırmak (`diff -u referans/boot/stage2.asm boot/stage2.asm`), (3) takılınca bakmak.
- Kullanıcının ortamı farklı olabilir (WSL2: gcc 15.2, nasm 3.01, QEMU 10.2.1). Referanstan farklı bir sonuç çıkarsa **nedenini araştır** (`docs/05`), referansı körü körüne uyma.
- `referans/` geçiş bitince silinebilir (git geçmişinde kalır); kullanıcıya sor.

## 7. Geri dönüş
Her aşama ayrı commit olduğundan geri almak kolaydır. Tamamen vazgeçmek: `git checkout master && git checkout uefi-son`.
