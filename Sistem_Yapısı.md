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

**Yapıldı** (`make test` uçtan uca geçiyor, ekran görüntüleri kontrol edildi)
- [x] Açılış: boot sektörü (INT 13h LBA) → Stage 2 (CPU kontrolü, A20, E820, VBE 1024x768x32)
      → protected mode → geçici sayfa tabloları (ilk 4 GiB) → long mode → kernel (`0x100000`)
- [x] Kernel temeli: `entry.asm`, düz binary, COM1, `panic`/`kassert`; kendi string/UTF-8/`kprintf`'imiz
- [x] Ekran: framebuffer, PSF1/PSF2 fontlar (5 gömülü, `font <ad>` ile değişir), metin konsolu, Türkçe Q klavye
- [x] **GDT + TSS + IDT**: 256 vektörlük tek giriş yolu (`isr.asm`), istisnada yazmaç dökümü; #DF ayrı yığında (IST)
- [x] **PIC + PIT**: IRQ'lar 32-47'ye taşındı, 100 Hz zamanlayıcı; klavye IRQ1 + halka tampon, boşta `hlt`
- [x] **Fiziksel bellek**: bitmap; E820 içe/dışa yuvarlama, ayrılmış bölge kazanır, ACPI geçerlilik biti
- [x] **Sanal bellek**: kendi PML4'ümüz, 4 KiB sayfalar; kod R-X, salt okunur R--, veri RW- + NX; adres 0 boş;
      framebuffer yazma birleştirmeli (PAT); CR0.WP; program başına ayrı adres alanı
- [x] **Heap**: 8 MiB sanal pencere, ilk-uyan + komşu birleştirme, çift `kfree` yakalanır
- [x] **Görevler**: çekirdek yığını başına görev, round-robin, 50 ms'de kesintili geçiş, uyku, ölü görev toplama
- [x] **Kullanıcı modu + sistem çağrıları**: halka 3, `int 0x80` (exit, write, sleep, uptime, getpid),
      kullanıcı işaretçisi denetimi, hatalı program yalnızca kendisi sonlanır
- [x] **Klavye girdisi**: bekleme kanalları (xv6 sleep/wakeup), `tty` (tampon, satır düzenleme, ön plan), Ctrl+C, `read`
- [x] **Program başlatan program**: `spawn` + `wait`, çıkış kodu, zombi/sahipsiz görev, argüman, boşta görevi
- [x] **Disk yazma + dosya sistemi**: ATA PIO okuma/yazma + FLUSH CACHE, iki disk, kendi FS biçimimiz (iki bölüm),
      dosya sistem çağrıları, `tools/fsutil` ana makine aracı
- [x] **OS içinde programlama**: `duzenle` (satır editörü) + `yorumla` (küçük Türkçe dil, `.tr` dosyaları); kalıcı
- [x] Komut satırı: `yardim temizle yaz[>dosya] bellek ekran font zaman dosyalar oku sil kopyala calistir gorevler
      durdur istisna`; yerleşik olmayan her sözcük program adıdır, sonuna `&` arka planda çalıştırır

**Sıradaki** (öneri, sıra esnek; ayrıntı `Os_docs/.../docs/04` "Sonrası")
- [ ] Yığın koruma sayfaları (yığın taşması şu an fark edilmeden belleği bozar)
- [ ] Dilde fonksiyon ve dizi; tam ekran editör (ok tuşları, imleç konumlama)
- [ ] Higher-half kernel, `syscall/sysret`, ELF yükleyici; dizinli dosya sistemi

Yeni özellik yalnızca gerçekten kullanılacağı zaman eklenir.

## Açılış akışı
```
BIOS → Stage 1 (0x7C00, 512 B, real mode): diskten Stage 2'yi ve kernel'i okur, Stage 2'ye atlar
     → Stage 2 (0x7E00, real mode): CPU kontrolü, A20, E820, VBE   (BIOS servisleri yalnızca real mode'da var)
               (protected mode): kernel'i 1 MiB'a kopyalar, GDT, geçici sayfa tabloları
               (long mode): PAE + EFER.LME + CR0.PG → RDI = 0x9000 (boot_info) → jmp 0x100000
     → Kernel _start (entry.asm): .bss sıfırla, yığın kur → kernel_main:
         seri + ekran → arch_init (GDT/TSS, IDT, PIC/PIT, klavye) → pmm_init → arch_paging_init (CR3)
         → heap_init → task_init → selftest → fs_init → sti → komut satırı (görev 0 "kabuk")
```
- **Diskler** (birincil IDE kanalı):

| Disk | Dosya | İçerik | Ömür |
|---|---|---|---|
| 0 (ana) | `build/os.img` (2 MiB) | sektör 0 stage1, 1-4 stage2, `kernel.bin`; **LBA 2048'den** "sistem" bölümü (salt okunur): programlar + `fs/sistem/*` | her `make`'te yeniden |
| 1 (yardımcı) | `kullanici.img` (4 MiB, proje kökü) | "kullanici" bölümü (yazılabilir), ilk içerik `fs/kullanici/*` | **kalıcı**: yalnızca yoksa oluşur, `make clean` silmez, `make disk-sifirla` sıfırlar |

  Parça boyutları Makefile'dan `-D` ile verilir; kernel 1 MiB'ı aşarsa derleme durur. `make test` kullanıcı diskinin
  temiz bir kopyasını (`build/test-disk.img`) kullanır.
- **Kernel:** düz binary, `0x100000`'a bağlı, `_start` ilk bayt. **Programlar:** `0x8000000000`'a bağlı düz binary,
  `-fpie` ile derlenir (kod modeli 2 GiB üstünde çalışsın diye). `.elf`'ler GDB için `build/` altında kalır.

## Bellek yerleşimi
Fiziksel (açılışta):
| Adres | İçerik |
|---|---|
| `0x0000–0xFFFFF` | IVT/BDA, bootloader tabloları (`0x1000`), Stage 1/2, **`boot_info` (`0x9000`)**, BIOS — PMM hiç vermez |
| `0x100000–` | **Kernel** (`.text` / `.rodata` / `.data+.bss` sayfa hizalı), arkasında PMM bitmap'i |
| geri kalan RAM | PMM'in dağıttığı sayfalar: sayfa tabloları, heap, görev yığınları, program sayfaları |

Sanal (kernel'in sayfa tabloları, `arch/x86_64/paging.c`):
| Sanal adres | PML4 | İçerik |
|---|---|---|
| `0` | 0 | **eşlenmemiş** (NULL → #PF) |
| `0x1000 – RAM sonu` | 0 | tüm RAM birebir (sanal = fiziksel), izinler bölüme göre |
| `0xFD000000…` | 0 | framebuffer, yazma birleştirmeli |
| `0x40_0000_0000` (256 GiB) | 0 | heap (8 MiB) |
| `0x80_0000_0000` (512 GiB) | 1 | **kullanıcı programı**: kod + 256 KiB `.bss`; 1 GiB üstünde argüman (256 B) ve yığın — her programın kendi PML4[1]'i |
Çekirdek yarısı (PML4[0]) tüm adres alanlarında ortaktır ama U=0 olduğu için programlara kapalıdır.

## `boot_info` sözleşmesi (`include/boot_info.h`)
Bootloader yazar, kernel okur; adres RDI'da. İçerik: `magic`, `version`, framebuffer (taban, boyut, genişlik,
yükseklik, **pitch**, bpp, renk kaydırma/boyut), E820 bellek haritası (**ham**, sırasız/çakışık olabilir —
sıralama/birleştirme kernel'in işi). Asm'deki `BI_*` ofsetleri ile C yapısı `_Static_assert` ile eşleştirilir;
yapı değişirse `version` artar. Kernel BIOS'a veya firmware'e doğrudan bağımlı olmaz, yalnızca bu yapıyı bilir.

## Dosya sistemi (`include/fs_format.h`, `kernel/fs.c`)
| Blok (512 B) | İçerik |
|---|---|
| 0 | süper blok: sihirli sayı `BFS1`, blok sayısı, bitmap boyu, ilk veri bloğu |
| 1-8 | dosya tablosu: 64 girdi × 64 B (ad 48 B, boyut, ilk blok, blok sayısı) |
| 9- | blok bitmap'i (bit i = blok i dolu) |
| sonrası | dosya içerikleri, her dosya **ardışık** |
Dizin yok; dosyalar **bütün olarak** okunur/yazılır. Ad önce kullanıcı, sonra sistem bölümünde aranır. Yazma sırası:
yeni bloklar → bitmap → tablo girdisi → eski blokları boşalt (yarıda kesilirse dosya bozulmaz, en kötü blok sızar).

## Sistem çağrıları (`include/syscall.h`, `int 0x80`; RAX = no, RDI/RSI/RDX = argümanlar)
| No | Çağrı | Açıklama |
|---|---|---|
| 0-4 | `exit(kod)` `write(metin, n)` `sleep(ms)` `uptime()` `getpid()` | temel |
| 5 | `read(tampon, boyut)` | klavyeden bir satır; yalnızca ön plan görevi okur, diğerleri bekler |
| 6-7 | `spawn(ad, argüman)` `wait(no)` | çocuk görev başlat / çıkış kodunu bekle (bu sürede klavye çocukta) |
| 8-10 | `file_read(ad, tampon, n)` `file_write(ad, veri, n)` `file_delete(ad)` | bütün dosya |
Her kullanıcı adresi (programın kendi `U` sayfası mı?) denetlenir; tek çağrıda en çok 64 KiB.

## Programlar ve dil
`merhaba` `selam` (read) `sayac` (sleep, arka plan) `sonsuz` (kesintili zamanlayıcı) `hata` (bellek koruması)
`kabukcuk` (spawn/wait) `duzenle` (satır editörü: `l`, `e [n]`, `d n`, `s n`, `k`, `c`) `yorumla` (dil).
Dil (`.tr`, komut satırı `yorumla` ile açar): `yaz a, b` · `oku x` · `x = ifade` · `eger ... ise ... degilse ... son` ·
`iken ... son`; tam sayı ve metin (≤127 B), `+ - * / %`, `= <> < > <= >=`, `ve veya degil`, `zaman`; `#` yorum.
Örnekler `fs/kullanici/`: `topla.tr`, `carpim.tr`, `tahmin.tr`.

## Dosya haritası
```
boot/stage1.asm, stage2.asm   yükleyici (bkz. Açılış akışı)
include/boot_info.h           bootloader ↔ kernel sözleşmesi
include/syscall.h             program ↔ kernel sözleşmesi (sistem çağrısı numaraları)
include/fs_format.h           dosya sisteminin diskteki biçimi (kernel + tools/fsutil ortak)
arch/x86_64/  x86_64.h        iç başlık: struct regs, seçiciler, in/out, MSR, CR2/CR3
              entry.asm       _start, arch_halt          linker.ld   bölümler + __text_end vb.
              gdt.c           GDT + TSS (rsp0, IST)      idt.c       IDT, istisna raporu, dağıtıcı
              isr.asm         256 kesme saplaması        irq.c       PIC, PIT, EOI, sahte IRQ
              switch.asm      bağlam değişimi, halka 3   cpu.c       arch_init, kesme bayrağı, yığın hazırlığı
              paging.c        sayfa tabloları, NX, PAT   ata.c       ATA PIO okuma/yazma, iki disk
              serial.c        COM1                       keyboard.c  PS/2 IRQ, Türkçe Q, Ctrl
kernel/include/arch.h         ortak kodun mimariden istediği her şey (+ kernel_* geri çağrıları)
kernel/  main.c     açılış sırası          pmm.c      bitmap sayfa ayırıcı     heap.c   kmalloc/kfree
         task.c     görevler, zamanlayıcı, bekleme kanalları, wait/zombi
         process.c  program yükleme (spawn), sistem çağrıları, program hatası
         tty.c      klavye tamponu, satır düzenleme, ön plan, Ctrl+C
         fs.c       dosya sistemi (iki bölüm) shell.c   komut satırı             memmap.c E820 tablosu
         console.c  seri + ekran           fbcon.c    metin konsolu            fb.c     piksel çizimi
         font.c     gömülü PSF fontlar     panic.c    panic/kassert            selftest.c açılış testleri
kernel/lib/   string.c, utf8.c, kprintf.c (libc yerine)
user/         ulib.h/.c (sistem çağrıları, _start, print, mem*/str*), user.ld, programlar (*.c)
tools/        fsutil.c: ana makinede FS imajı oluşturur/listeler/okur (libc ile; OS'e girmez)
fs/sistem/    sistem bölümüne konan dosyalar   fs/kullanici/  kullanıcı diskinin ilk içeriği
Os_docs/      planlama belgeleri ve referans uygulama (salt okunur kaynak)
build/        çıktılar (git'e girmez): os.img, kernel.elf, user/*.elf, programs/, system.fs, fsutil,
              user-empty.img, test-disk.img, serial*.log, screen1..5.png     kullanici.img: kalıcı kullanıcı diski
```
Tek mimari varken `ARCH` / `config.mk` gibi çoklu mimari altyapısı **kurulmaz**; ortak/mimariye özel ayrımı korunur.

## Mimari kararlar
- BIOS + kendi iki aşamalı NASM yükleyicimiz; gerekçe `Os_docs/.../docs/02` §2 ve `docs/09` K1.
- C (freestanding, `-std=c11`) + NASM. Ayrı cross-compiler yok: sistem `gcc` + `ld` + `objcopy`.
- Kernel derleme bayrakları: `-ffreestanding -nostdlib -nostdinc -isystem $(gcc -print-file-name=include)`
  (libc başlığı sızamaz), `-mno-red-zone -mgeneral-regs-only` (kesme kodu yığını/SSE durumunu bozmasın),
  `-fno-stack-protector -fno-pic` (bunlar için çalışma zamanı desteği yok), `-Wall -Wextra`.
  Kernel düşük adreste (`0x100000`) olduğundan varsayılan `-mcmodel=small` yeterli.
  `limits.h` kullanma (sistem başlığını çağırır).
- Monolitik kernel. Bootloader'ın tabloları yalnızca açılış içindir; kernel kendi tablolarını kurar (RAM birebir,
  4 KiB sayfa: tek bir eşleme fonksiyonu, büyük sayfa kodu yok). Kernel düşük adreste kalır (higher-half yok).
- **Eşzamanlılık:** tek işlemci; ortak veriye (görev listesi, PMM, heap, konsol) dokunurken kesmeler kapatılır
  (`arch_irq_save/restore`). Sistem çağrıları kesme kapısından girer, bu yüzden bölünmeden çalışır.
- **Görev değişimi:** yalnızca callee-saved yazmaçlar + RSP (xv6 yaklaşımı); zamanlayıcı kesmesi EOI'yi önce gönderir,
  sonra `schedule()` çağırır. Kabuk görevi hiç uyumaz, beklerken `hlt` yapar; ayrı bir "boşta" görevi gerekmez.
  Ölen görevin yığını kendi üstünde çalışırken bırakılamaz → bir sonraki görev değişiminde toplanır.
- **Kullanıcı modu:** `int 0x80` (DPL 3 kapı), `iretq` ile halka 3'e geçiş, TSS.rsp0 her görev değişiminde güncellenir.
  Program sayfaları U+W+X (kod/veri ayrımı yok, sadelik için). Programlar SSE kullanmaz (`-mgeneral-regs-only`):
  görev değişiminde FPU/SSE durumu kaydedilmiyor.
- **Bekleme:** xv6 modeli: görev bir "kanal" adresinde `task_block` ile uyur, olay sahibi `task_wake` ile uyandırır;
  koşul kesmeler kapalıyken denetlenir (kayıp uyandırma yok). Hazır görev yoksa "bosta" görevi `hlt` yapar.
- **Görev yaşamı:** biten görevin ebeveyni varsa çıkış kodu alınana kadar zombi kalır; yoksa hemen toplanır.
  Arka plan (`&`) programları sahipsizdir. Durdurulan/hata yapan programın çıkış kodu 255.
- **Klavye:** sürücü yalnızca tuşu çevirir; tampon, ön plan ve Ctrl+C `kernel/tty.c`'de. Açılış sürerken basılan
  tuşlar bilerek atılır (8042 tamponu boşaltılır).
- **Disk:** birincil IDE kanalı, ana + yardımcı disk, PIO; her yazmadan sonra FLUSH CACHE. `pc` makinesinde çalışır;
  `q35` AHCI kullandığı için orada iki bölüm de bağlanamaz, sistemin geri kalanı çalışır.
- **Kullanıcı programları:** `.bss` dosyaya girmez, çekirdek imajın arkasına 256 KiB sıfır bellek eşler
  (`user.ld` aşımı derlemede yakalar). Programlarda heap yok; editör ve yorumlayıcı sabit diziler kullanır.
- Fontlar derlemede `/usr/share/consolefonts`'tan açılıp `.incbin` ile gömülür.
- Test: QEMU başsız, seri port logu + `screendump`; GDB + QEMU gdbstub (`hbreak` kullan).
- `make test` (`run.sh --test`) monitörden `sendkey` ile gerçek tuşlar gönderir; QEMU'yu iki kez başlatır:
  1 klavye · 2 font + kaydırma · 3 programlar, arka plan, bellek koruması · 4 `read`, Ctrl+C, `kabukcuk` (spawn/wait)
  · 5 dosya komutları, editörle program yazma, `.tr` çalıştırma · 6 yeniden başlatma sonrası kalıcılık (+ `fsutil oku`)
  · 7 çekirdek istisnası. `build/screen1..5.png`'yi **açıp bak**. `run.sh`'deki `type_text` metni Türkçe Q'ya göre
  fiziksel tuşlara çevirir (ör. `semicolon` = ş, `i` = ı, `apostrophe` = i, `slash` = ., `grave_accent` = ").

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
  255 MiB kullanılabilir, açılış sonrası ≈245 MiB boş; `q35`'te de açılıyor (9 bölge, disk yok).
  Kernel ≈ 100 KiB (sınır: stage1'in yükleme tamponu ≈ 575 KiB). NX işlemcide destekleniyor ve etkin.
- Kaynak notu: OSDev wiki otomatik isteklere 403 veriyor; ATA ayrıntıları xv6 `ide.c` ve QEMU belgesinden doğrulandı.
- Görsel kontrol: parlak renkler küçük ölçekte beyaz gibi görünür; şüphede PNG piksel değerine bak.

## Raspberry Pi (askıda)
Karar verilirse ayrı bir yükleyici aynı `boot_info`'yu doldurur. Claude yalnızca `build/` altında dosya üretir;
SD karta **kullanıcı** yazar. O zamana kadar Pi'ye özgü kod yazılmaz.
