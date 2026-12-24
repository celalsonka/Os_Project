# OS — Sistem Yapısı

Sıfırdan yazılan 64-bit işletim sistemi (bitirme projesi): x86_64 PC'de eski BIOS ile, Raspberry Pi 4'te GPU
firmware'i ile açılır; yükleyici, kernel ve kernel'in kütüphanesi tamamen bizim kodumuzdur. Önceki UEFI/gnu-efi sürümü `uefi-son` git etiketinde durur
(yalnızca fikir için bakılır, kod taşınmaz; bu sürüm baştan ve daha sade yazılıyor).
**OS'in kendisi tamamen İngilizce** (kod, yorumlar, mesajlar, komutlar); bu belgeler Türkçe.

## Hedef platform
| Platform | Mimari | Durum |
|---|---|---|
| **PC / QEMU** | x86_64, eski BIOS (QEMU'nun SeaBIOS'u, makine `pc`) | Aktif, **referans platform** (K18) |
| **Raspberry Pi 4 Model B** | aarch64 (BCM2711, Cortex-A72), Pi GPU firmware'i (K19) | QEMU `raspi4b`'de ve **gerçek Pi 4'te** çalışıyor (2026-12-12; USB klavye 2026-12-24'te gerçek Pi'de çalıştı; HDMI ekran gözle görülmedi) |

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
- [x] **Disk**: ATA PIO okuma/yazma, iki disk, yazma bariyeri (`arch_disk_flush` = FLUSH CACHE)
- [x] **FAT16** (`kernel/fat.c`): kök dizin, 8.3 adlar, okuma/yazma/silme; iki bölüm (sistem salt okunur, kullanıcı
      yazılabilir); diskler Linux'un `mkfs.fat`/`mcopy` araçlarıyla oluşturulur, `fsck.fat` ile denetlenir
- [x] **Çalıştırılabilir biçim** (`include/exe.h`): 16 baytlık başlık (`EXE1`, toplam bellek) + düz imaj
- [x] **OS içinde C**: `edit` (satır editörü) + `cc` (C alt kümesi → x86-64 makine kodu → çalıştırılabilir dosya);
      programların C kütüphanesi `fs/system/libc.c` (printf, malloc...), `cc` ile derlenir; `x.c` yazınca derle+çalıştır
- [x] Komut satırı: `help clear echo[>file] mem screen font uptime ls cat rm cp run ps kill fault`; yerleşik
      olmayan her sözcük program adıdır, sonuna `&` arka planda çalıştırır
- [x] **USB klavye** (`kernel/usb.c`): xHCI denetleyicisi (`arch_xhci_base`: PC'de PCI taraması), halkalar, port
      sıfırlama, cihaz adresleme, **tek seviye hub** (route string, transaction translator), HID "boot" klavye
      raporu → ortak Türkçe Q tablosu (`kernel/keymap.c`); kesme yerine her saat tikinde yoklama (K22)
- [x] **DOOM** (sanal makinede, 2026-12-17; `user/doom/`): id Software'in kaynağı (doomgeneric, GPL) bizim sistemde
      bir program olarak çalışır. Bizim yazdıklarımız: `draw` (resim çizme), `file_size`/`file_read_at` (dosyayı
      istenen yerden okuma), `key_event` (tuş basma/bırakma olayları; PS/2 ve USB) çağrıları, 32 MiB program sınırı,
      `user/doom/port/` (DOOM'un C kütüphanesi + platform kodu). Oyun verisi `doom1.wad` (shareware, git'e girmez,
      `make` indirip MD5'ini denetler). Sanal PC'de oynanır (`make run` → `doom`); sanal Pi'de demo oynar (seri portta
      basma/bırakma yok). Gerçek Pi'de USB klavyeyle oynanabilir (birleştirildi 2026-12-24; denenmedi)
- [x] **Kelime işlemci** (`word`, 2026-12-24; `user/word/`): A4 sayfa görünümü (96 dpi), kalın/eğik/altı çizili, 5 boy,
      hizalama, seçim, pano, geri al/yinele, bul; dosya biçimi **RTF** (Microsoft Word de açar) ya da düz metin. Yeni
      `read_key` çağrısı, ok/Home/End/Page/Delete tuşları (PS/2, USB, seri kaçış dizileri), USB'de tuş tekrarı.
      Sanal PC ve sanal Pi'de çalışıyor; gerçek Pi'de denenmedi

**Pi 4 taşıması** (K18-K21; kullanıcı tek seferde istedi, her paket ayrı commit, x86 `make test` hiç bozulmaz)
- [x] A yorum düzeltmeleri · [x] 0 kararlar + `ARCH` altyapısı
- [x] 1 aarch64 açılışı + PL011 UART · [x] 2 istisnalar, GIC-400, generic timer · [x] 3 mailbox → `boot_info`, HDMI ekran
- [x] 4 MMU, heap, görevler · [x] 5 EL0 + `svc`, programlar, SD kart + FAT, UART klavye · [x] 6 UART zincirleme yükleyici
- [x] 7 `cc` aarch64 arka ucu · [x] 8 **USB klavye** (2026-12-24, gerçek Pi'de çalıştı): `arch/aarch64/pci.c` BCM2711
      PCIe denetleyicisini kurar (bağlantı, pencereler, köprü), firmware'e VL805'in programını yükletir (mailbox);
      Pi'nin soketleri kart üzerindeki bir hub'ın arkasında (klavye "port 1.1", düşük hız → hub'ın TT'si). PCIe yalnızca
      firmware'in device tree'sinde (x0) `brcm,bcm2711-pcie` varsa kurulur (QEMU `raspi4b`'de yok, erişim abort verir)
- [x] 9 **Gerçek Pi 4'te ilk açılış** (2026-12-12): firmware → çekirdek, komut satırı (seri), bellek, EMMC2 SD kart,
      programlar, OS içinde `cc` ile derleme, zincirleme yükleyici. Bulunan tek hata SD okuma CRC hatalarıydı: veri saati
      25 → 12,5 MHz, hatada kart durumu (CMD13) + 10 ms ara + yeniden deneme (`sd.c`, ölçümler yorumda)

**Sıradaki** (öneri, sıra esnek; ayrıntı `Os_docs/.../docs/04` "Sonrası")
- [ ] Gerçek Pi'de `word`'ü ve DOOM'u monitör + USB klavyeyle denemek; Pi'de HDMI ekranı gözle doğrulamak
- [ ] Yığın koruma sayfaları (yığın taşması şu an fark edilmeden belleği bozar)
- [ ] `cc`: struct, switch, unsigned; tam ekran editör (ok tuşları, imleç konumlama)
- [ ] FAT: alt dizinler ve uzun adlar (LFN); higher-half kernel, `syscall/sysret`

Yeni özellik yalnızca gerçekten kullanılacağı zaman eklenir.

## Açılış akışı
```
BIOS → Stage 1 (0x7C00, 512 B, real mode): diskten Stage 2'yi ve kernel'i okur, Stage 2'ye atlar
     → Stage 2 (0x7E00, real mode): CPU kontrolü, A20, E820, VBE   (BIOS servisleri yalnızca real mode'da var)
               (protected mode): kernel'i 1 MiB'a kopyalar, GDT, geçici sayfa tabloları
               (long mode): PAE + EFER.LME + CR0.PG → RDI = 0x9000 (boot_info) → jmp 0x100000
     → Kernel _start (entry.asm): .bss sıfırla, yığın kur → kernel_main:
         seri + ekran → arch_init (GDT/TSS, IDT, PIC/PIT, klavye) → pmm_init → arch_paging_init (CR3)
         → heap_init → task_init → selftest → fs_init → sti → usb_init (task_sleep ile bekler) → komut satırı (görev 0 "shell")
```
- **Pi 4:** GPU firmware'i (`start4.elf`) SD kartın ilk bölümünden `config.txt`'yi ve `kernel8.img`'i okur, çekirdeği
  `0x80000`'a koyup 4 çekirdeği EL2'de başlatır → `entry.S`: 1-3. çekirdekler uyur, EL2 → EL1, .bss, yığın →
  `boot.c`: mailbox'tan bellek boyutu + 1024×768×32 framebuffer → aynı `boot_info` → aynı `kernel_main`
  (arch_init = istisna vektörleri, GIC-400, generic timer, UART kesmesi). İsteğe bağlı: `kernel=loader.img` ile
  önce UART zincirleme yükleyici açılır, çekirdeği seri porttan alır (`make ARCH=aarch64 send`).
- **Diskler** (birincil IDE kanalı):

| Disk | Dosya | İçerik | Ömür |
|---|---|---|---|
| 0 (ana) | `build/os.img` (9 MiB) | sektör 0 stage1, 1-4 stage2, `kernel.bin`; **LBA 2048'den** "system" FAT16 bölümü (8 MiB, salt okunur): programlar + `fs/system/*` | her `make`'te yeniden |
| 1 (yardımcı) | `user.img` (16 MiB, proje kökü) | "user" FAT16 bölümü (yazılabilir), ilk içerik `fs/user/*` | **kalıcı**: yalnızca yoksa oluşur, `make clean` silmez, `make reset-disk` sıfırlar |

  Pi: tek SD kart (`build/aarch64/sd.img`, 64 MiB, MBR): bölüm 1 = "system" FAT16 (16 MiB, Pi'nin açılış bölümü:
  firmware + `config.txt` + `kernel8.img` + `loader.img` + programlar), bölüm 2 = "user" FAT16. Disk 0 = tüm kart,
  disk 1 = bölüm 2 (`sd.c` MBR'den bulur). QEMU kartı `EMMC`'ye, gerçek Pi 4 `EMMC2`'ye bağlar; sürücü ikisini de dener.
  Parça boyutları Makefile'dan `-D` ile verilir; kernel 1 MiB'ı aşarsa derleme durur. `make test` kullanıcı diskinin
  temiz bir kopyasını (`build/test-disk.img`) kullanır.
- **Kernel:** düz binary, `0x100000`'a bağlı, `_start` ilk bayt. **Programlar:** `0x8000000000`'a bağlı, 16 baytlık
  `exe.h` başlığıyla başlayan düz imaj; giriş başlıktan hemen sonra. gcc ile derlenenler `-fpie` (kod modeli 2 GiB
  üstünde çalışsın diye) ve `user/user.ld` (başlık `.text`'in içinde, hizalama boşluğu girmesin diye) kullanır.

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
| `0x80_0000_0000` (512 GiB) | 1 | **kullanıcı programı**: başlık + kod + veri + `.bss` (başlıktaki boyut kadar, ≤ 32 MiB); 1 GiB üstünde argüman (256 B) ve 64 KiB yığın — her programın kendi PML4[1]'i |
Çekirdek yarısı (PML4[0]) tüm adres alanlarında ortaktır ama U=0 olduğu için programlara kapalıdır.
USB denetleyicisinin yazmaçları (PCI BAR0) kullanılırken birebir ve önbelleksiz (`MAP_DEVICE`) eşlenir; denetleyicinin
okuyup yazdığı halkalar `MAP_DMA` sayfalarda (Pi'de önbelleksiz: PCIe işlemcinin önbelleğini görmez; PC'de sıradan RAM).
Pi'de VL805'in yazmaçları CPU `0x6_0000_0000` = PCIe `0xF8000000` penceresinde; PCIe `0`-4 GiB = RAM (DMA).

Pi 4 (`arch/aarch64/paging.c`): aynı 4 seviye / 4 KiB yapı ve aynı sanal yerleşim (L0[1] = program, heap 256 GiB).
Fiziksel: kernel `0x80000`, RAM firmware'in bildirdiği ilk bölge (~1 GiB altı, GPU payı hariç), çevre birimleri
`0xFE000000–` (UART `0xFE201000`, mailbox `0xFE00B880`, SD `0xFE300000`/`0xFE340000`), GIC-400 `0xFF840000`;
bunlar "device" bellek türüyle (MAIR 1), framebuffer önbelleksiz (MAIR 2) eşlenir.

## `boot_info` sözleşmesi (`include/boot_info.h`)
Bootloader yazar, kernel okur; adres RDI'da. İçerik: `magic`, `version`, framebuffer (taban, boyut, genişlik,
yükseklik, **pitch**, bpp, renk kaydırma/boyut), E820 bellek haritası (**ham**, sırasız/çakışık olabilir —
sıralama/birleştirme kernel'in işi). Asm'deki `BI_*` ofsetleri ile C yapısı `_Static_assert` ile eşleştirilir;
yapı değişirse `version` artar. Kernel BIOS'a veya firmware'e doğrudan bağımlı olmaz, yalnızca bu yapıyı bilir.

## Dosya sistemi: FAT16 (`kernel/fat.c`)
Bölüm: önyükleme sektörü (BPB) | FAT #1 | FAT #2 | kök dizin (512 girdi) | veri kümeleri (1 küme = 1 sektör).
FAT, küme başına 16 bitlik bir dizi: 0 = boş, aksi halde dosyanın sonraki kümesi, ≥ 0xFFF8 = son küme; dosyanın ilk
kümesi ve boyutu 32 baytlık dizin girdisinde. Tür küme sayısıyla belirlenir (4085 ≤ n < 65525 → FAT16).
- Bağlanırken FAT ve kök dizin belleğe alınır; değişen sektörler (FAT'te her kopya) geri yazılır.
- **Yazma sırası** (her adım arasında disk bariyeri): yeni içerik boş kümelere → FAT'te zincirlenir → dizin girdisi
  yeni zinciri gösterir → eski zincir boşaltılır. Elektrik kesilirse en kötü "kayıp küme" kalır (fsck.fat onarır).
- Yalnızca kök dizin ve 8.3 adlar (`hello.c`); uzun ad (LFN) girdileri atlanır, silinirken onlar da silinir.
- Ad önce kullanıcı, sonra sistem bölümünde aranır. Linux aynı diskleri okuyabilir: `mdir -i user.img ::`,
  `mtype -i user.img ::test.c`, `fsck.fat -n user.img`.

## Sistem çağrıları (`include/syscall.h`; x86: `int 0x80`, RAX = no, RDI/RSI/RDX/R10 = argümanlar; Pi: `svc #0`, X8 = no, X0-X3)
| No | Çağrı | Açıklama |
|---|---|---|
| 0-4 | `exit(kod)` `write(metin, n)` `sleep(ms)` `uptime()` `getpid()` | temel |
| 5 | `read(tampon, boyut)` | klavyeden bir satır; yalnızca ön plan görevi okur, diğerleri bekler |
| 6-7 | `spawn(ad, argüman)` `wait(no)` | çocuk görev başlat / çıkış kodunu bekle (bu sürede klavye çocukta) |
| 8-10 | `file_read(ad, tampon, n)` `file_write(ad, veri, n)` `file_delete(ad)` | bütün dosya (8.3 ad) |
| 11 | `draw(pikseller, en, boy)` | 0xRRGGBB resmi ekrana sığan en büyük tam katla büyütüp ortaya çizer (DOOM için); boyut sınırı 256 KiB değil, ekran |
| 12-13 | `file_size(ad)` `file_read_at(ad, tampon, n, konum)` | dosyayı istenen bayttan okur (DOOM'un 4 MiB'lık oyun dosyası parça parça); sonda 0 |
| 14 | `key_event()` | sıradaki tuş olayı: `KEY_EVENT_PRESSED` (0x100) \| tuş numarası ("set 1"), yoksa 0; ilk çağrıda satır girişi kapanır |
| 15 | `read_key(bekle)` | sıradaki tuş: karakter, Ctrl+harf (1-26) ya da `KEY_NAV_*` (oklar...; Shift/Ctrl bitleri); yankısız. İlk çağrıdan sonra Ctrl+C programı durdurmaz, tuş olarak gelir |
Her kullanıcı adresi (programın kendi `U` sayfası mı?) denetlenir; tek çağrıda en çok 256 KiB (dosyalar bütün yazılır:
DOOM'un en büyük kaydı 176 KiB).

## Programlar ve C derleyicisi
Sistem bölümü: `hello` · `greet` (read) · `counter` (sleep, arka plan) · `spin` (kesintili zamanlayıcı) · `crash`
(bellek koruması) · `colors` (draw: renk geçişi + kayan kare) · `bigprog` (12 MiB program, `file_read_at`) · `doom` (`user/doom/README.md`) · `minish` (spawn/wait) · `word` (kelime işlemci; kılavuzu `word guide.rtf`) · `edit` (satır editörü: `p`, `i [n]`, `c n`, `d n`, `w`, `q`) · `cc` · `libc.c`.
**`cc`** (`user/cc.c`, chibicc'nin aşamaları): sözcükleyici → tipli AST → yığın makinesi tarzı makine kodu (her ifade
RAX / X0'da, ikili işleçte sağ taraf yığına) → bağlama (çağrı ve adres düzeltmeleri). Assembler yok, komutlar bayt bayt.
Yalnızca kod üretimi işlemciye bağlı: `cc.c` ne yapılacağını söyler (it, yükle, karşılaştır, atla), arka uç nasıl
yapılacağını: `user/cc-x86_64.c` / `user/cc-aarch64.c` (`cc` hangi işlemci için derlendiyse o). aarch64'te 64 bitlik
sabitler kodun içinde "literal" olarak durur; sıfıra bölme tuzak kurmaz, 0 verir.
Desteklenen C: `int` (64 bit) / `long`, `char`, `void`, işaretçi, (çok boyutlu) dizi, global/yerel değişken, (özyinelemeli,
değişken argümanlı) fonksiyon, if/else, while, do/while, for, break, continue, return, tüm aritmetik/bit/mantık/
karşılaştırma işleçleri, `?:`, bileşik atama, `++/--`, `&`, `*`, `[]`, `sizeof`, cast, metin/karakter sabiti.
Yok: struct/union/enum, float, unsigned, switch, goto, fonksiyon işaretçisi, önişlemci (`#` satırları atlanır).
Çağrı düzeni bizim: argümanlar sağdan sola itilir (`printf` C'de yazılabilsin diye), dönüş RAX.
Kullanım: `edit test.c` → `test.c` (derle + çalıştır) ya da `cc test.c` → `test`. Örnekler `fs/user/`:
`welcome.c`, `sum.c`, `primes.c`, `guess.c`. Derleyici testleri: `tests/cc_test.c` (37 kontrol), `make test-cc`
(ana makinede: `tests/host/` derleyiciyi Linux'ta çalıştırır, çıktıyı sistem çağrılarını taklit ederek koşturur;
yalnızca x86 arka ucu). aarch64 arka ucu Pi testinde OS'in içinde sınanır (`cc_test.c` SD karta kopyalanır).

## Dosya haritası
```
boot/stage1.asm, stage2.asm   yükleyici (bkz. Açılış akışı)
include/boot_info.h           bootloader ↔ kernel sözleşmesi
include/syscall.h             program ↔ kernel sözleşmesi (sistem çağrısı numaraları)
include/exe.h                 çalıştırılabilir dosya başlığı (gcc programları, cc ve kernel ortak)
arch/x86_64/  x86_64.h        iç başlık: struct regs, seçiciler, in/out, MSR, CR2/CR3
              entry.asm       _start, arch_halt          linker.ld   bölümler + __text_end vb.
              gdt.c           GDT + TSS (rsp0, IST)      idt.c       IDT, istisna raporu, dağıtıcı
              isr.asm         256 kesme saplaması        irq.c       PIC, PIT, EOI, sahte IRQ
              switch.asm      bağlam değişimi, halka 3   cpu.c       arch_init, kesme bayrağı, yığın hazırlığı
              paging.c        sayfa tabloları, NX, PAT   ata.c       ATA PIO okuma/yazma, iki disk
              serial.c        COM1                       keyboard.c  PS/2 IRQ, değiştirici tuşlar
              pci.c           PCI taraması: xHCI denetleyicisini bulur (0xCF8/0xCFC)
arch/aarch64/ aarch64.h       iç başlık: struct regs, MMIO, sistem yazmaçları
              entry.S         _start, çekirdek park, EL2→EL1   linker.ld  0x80000
              vectors.S       istisna vektör tablosu     exception.c istisna raporu, svc, dağıtıcı
              irq.c           GIC-400, generic timer     cpu.c       arch_init, DAIF, yığın hazırlığı
              switch.S        bağlam değişimi, EL0'a geçiş  paging.c  çeviri tabloları, MAIR
              boot.c          boot_info'yu doldurur      mailbox.c   GPU firmware'i ile konuşma
              serial.c        PL011 UART (çıkış + klavye)   sd.c     SDHCI SD kart sürücüsü
              pci.c           PCIe denetleyicisi + VL805 (USB)  config.txt  firmware ayarları
              loader/         loader.S (UART zincirleme yükleyici), send-kernel.sh (PC tarafı)
arch/<arch>/  arch.mk, run.sh mimarinin derleme kuralları ve QEMU testi
kernel/include/arch.h         ortak kodun mimariden istediği her şey (+ kernel_* geri çağrıları)
kernel/  main.c     açılış sırası          pmm.c      bitmap sayfa ayırıcı     heap.c   kmalloc/kfree
         task.c     görevler, zamanlayıcı, bekleme kanalları, wait/zombi
         process.c  program yükleme (spawn), sistem çağrıları, program hatası
         tty.c      klavye tamponu, satır düzenleme, ön plan, Ctrl+C
         fat.c      FAT16 (iki bölüm)       shell.c    komut satırı             memmap.c E820 tablosu
         console.c  seri + ekran           fbcon.c    metin konsolu            fb.c     piksel çizimi
         usb.c      xHCI + USB HID klavye  keymap.c   Türkçe Q (PS/2 ve USB ortak)
         font.c     gömülü PSF fontlar     panic.c    panic/kassert            selftest.c açılış testleri
kernel/lib/   string.c, utf8.c, kprintf.c (libc yerine)
user/         ulib.h/.c (sistem çağrıları, _start, print, mem*/str*), user.ld, programlar (*.c), cc.c (derleyici),
              cc-x86_64.c / cc-aarch64.c (derleyicinin arka uçları, cc.c içine #include edilir)
user/word/    kelime işlemci: word.c (tuşlar, komutlar), doc.c (metin, seçim, geri alma), view.c (satır/sayfa düzeni,
              çizim), font.c (5 boy Terminus), rtf.c (RTF/metin okuma-yazma), word.h (hücre biçimi, ortak bildirimler)
user/doom/    DOOM (doomgeneric, GPL, bizim değil) + port/ (bizim: libc.c, include/, doomgeneric_os.c); doom1.wad indirilir
fs/system/    sistem bölümüne konan dosyalar (libc.c, readme.txt, guide.rtf)   fs/user/  kullanıcı diskinin ilk içeriği
tests/        cc_test.c (derleyici testi), run_cc_test.sh, host/ (derleyiciyi Linux'ta çalıştıran yardımcılar)
Os_docs/      planlama belgeleri ve referans uygulama (salt okunur kaynak)
build/<arch>/ çıktılar (git'e girmez): x86: os.img, test-disk.img, screen1..4.png · aarch64: kernel8.img, loader.img,
              sd.img, sdcard.img (+ firmware/), test-sd.img, screen1..3.png · ortak: kernel.elf, programs/,
              system.fs, user-empty.img, serial*.log; build/cctest/    user.img: kalıcı x86 kullanıcı diski
```
İki mimari: `make ARCH=x86_64|aarch64` (varsayılan x86_64), çıktılar `build/<arch>/`, mimariye özgü kurallar
`arch/<arch>/arch.mk` (K20). Ortak koda `#ifdef` serpiştirilmez; fark `arch.h` arkasında kalır.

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
  sonra `schedule()` çağırır. Ölen görevin yığını kendi üstünde çalışırken bırakılamaz → bir sonraki görev değişiminde toplanır.
- **Kullanıcı modu:** `int 0x80` (DPL 3 kapı), `iretq` ile halka 3'e geçiş, TSS.rsp0 her görev değişiminde güncellenir.
  Program sayfaları U+W+X (kod/veri ayrımı yok, sadelik için). Programlar SSE kullanmaz (`-mgeneral-regs-only`):
  görev değişiminde FPU/SSE durumu kaydedilmiyor.
- **Bekleme:** xv6 modeli: görev bir "kanal" adresinde `task_block` ile uyur, olay sahibi `task_wake` ile uyandırır;
  koşul kesmeler kapalıyken denetlenir (kayıp uyandırma yok). Hazır görev yoksa "idle" görevi `hlt` yapar.
- **Görev yaşamı:** biten görevin ebeveyni varsa çıkış kodu alınana kadar zombi kalır; yoksa hemen toplanır.
  Arka plan (`&`) programları sahipsizdir. Durdurulan/hata yapan programın çıkış kodu 255.
- **Klavye:** sürücü yalnızca tuşu çevirir; tampon, ön plan ve Ctrl+C `kernel/tty.c`'de. Açılış sürerken basılan
  tuşlar bilerek atılır (8042 tamponu boşaltılır). Üç kaynak: PS/2 (x86), USB (xHCI, ortak kod; tuş konumları PS/2
  "set 1" numarasına çevrilir, düzen `keymap.c`'de ortak), seri port (Pi: terminal UTF-8 gönderir, düzen terminalde).
  Bir tuş görevi değiştirebilir (Ctrl+C programı durdurur): bu yüzden EOI / sonraki USB rapor isteği tuştan **önce**.
  Oyunlar için ikinci yol: sürücüler her basma/bırakmayı `kernel_key_event` ile bildirir; ön plandaki program
  `key_event` çağrısını bir kez kullanınca tuşlar satır tamponu yerine olay kuyruğuna gider (Ctrl+C yine durdurur).
  Ok tuşları "set 1"de 0xE0 + tuş takımı 8/4/6/2 kodlarıdır, bu numaralarla gelir.
  Üçüncü yol tam ekran programlar için: `read_key` satır tamponundan tek tuş verir (düzen çekirdekte kalır, seri port da
  çalışır). Seri portta tek başına Esc, kaçış dizisinin başı sanılır: Esc için iki kez basılır.
- **`word`:** belge tek dizi; hücre = karakter + biçim bitleri, hizalama paragraf işaretinin (`\n`) hücresinde. Her
  tuşta tüm belge yeniden dizilir ve ekran baştan çizilir (`draw`). Geri alma = belgenin tam kopyaları (64). Kalın ve
  eğik, normal harften çizerken üretilir. Boylar Courier New ile aynı genişlikte (10-20 pt): satırlar Word'de de aynı
  yerden bölünür. Ctrl+I yok (seri portta Tab ile aynı bayt): eğik = Ctrl+T.
- **Ekran ve programlar:** `draw` programın resmini büyütüp ortaya çizer. Program biterken son resmi hâlâ ekrandaysa
  (sonra yazı yazmadıysa) çekirdek konsolu temizler; yazdıysa o yazı (ör. DOOM'un hata mesajı) kalır.
- **Disk:** birincil IDE kanalı, ana + yardımcı disk, PIO; dosya sistemi adımları arasında FLUSH CACHE bariyeri.
  `pc` makinesinde çalışır; `q35` AHCI kullandığı için orada iki bölüm de bağlanamaz, sistemin geri kalanı çalışır.
- **Kullanıcı programları:** `.bss` dosyaya girmez; başlıktaki `memory_size` kadar sıfırlanmış sayfa eşlenir.
  gcc ile derlenen programlarda heap yok (sabit diziler); `cc` ile derlenenlerde libc'nin 256 KiB'lık `malloc`'u var;
  DOOM'un kendi kütüphanesinde 16 MiB'lık `.bss` alanında ilk-uyan `malloc` var. Programlarda float yok
  (`-mgeneral-regs-only`): DOOM'un 4 dosyasındaki float kullanımı `OS port:` yorumuyla değiştirildi.
- Fontlar derlemede `/usr/share/consolefonts`'tan açılıp `.incbin` ile gömülür.
- Test: QEMU başsız, seri port logu + `screendump`; GDB + QEMU gdbstub (`hbreak` kullan).
- **Pi farkları:** istisnalar VBAR_EL1 tablosundan, sistem çağrısı `svc` (ESR EC 0x15), kesmeler GIC-400 üzerinden
  (EOI işleyiciden önce), zamanlayıcı çekirdeğin sanal zamanlayıcısı; programlar için yığın hizalama denetimi kapalı
  (SCTLR.SA0), `cc` 8 baytlık itmeler yapabilsin diye; kod yazıldıktan sonra komut önbelleği temizlenir
  (`arch_code_written`). Tek çekirdek çalışır.
- `make test`: önce `make test-cc` (derleyici + örnekler ana makinede), sonra `run.sh --test` monitörden `sendkey` ile
  gerçek tuşlar gönderir; QEMU'yu iki kez başlatır: 1 klavye · 2 font + kaydırma · 3 programlar, arka plan, bellek
  koruması · 4 `read`, Ctrl+C, `minish` (spawn/wait) · 5 dosya komutları, **editörle C yazıp OS içinde derleme ve
  çalıştırma** · 6 ana makinede `fsck.fat` + `mtype`, yeniden açılışta derlenmiş programın kalıcılığı · 7 çekirdek
  istisnası; 6b ikinci açılış **yalnızca USB klavye** ile (`-M pc,i8042=off`, `qemu-xhci`, klavye bir `usb-hub`'ın 2. portunda).
  5b `word` (biçim, kopyala/yapıştır, geri al, bul; kayıt `cat` ile denetlenir), 6b2 USB klavyeyle `word` + tuş tekrarı.
  6c DOOM (USB klavyeyle menüden çıkış). 3. adımda `colors` (draw) ve `bigprog` (32 MiB sınırı, `file_read_at`).
  aarch64 (`raspi4b`): tuşlar seri porttan; 1 klavye · 2 font · 3 programlar · 4 read/Ctrl+C/minish · 5 dosyalar, editör,
  `cc` ve OS içinde `cc_test.c` · 6 fsck + yeniden açılış · 6c DOOM (demo, Ctrl+C) · 7 istisna · 8 zincirleme yükleyici.
  `build/<arch>/screen*.png`'yi **açıp bak**. `run.sh`'deki `type_text` metni Türkçe Q'ya göre fiziksel
  tuşlara çevirir (ör. `semicolon` = ş, `i` = ı, `apostrophe` = i, `alt_r-7` = {, `shift-backslash` = ;).

## Taşınabilirlik
- Ortak kernel mantığı (bellek yöneticisi, heap, çizim, veri yapıları) `asm`/port I/O içermez.
- Mimariye özel her şey `arch/<arch>/` altında, küçük bir arayüz başlığının (`kernel/include/arch.h`) arkasında.
- Sabit genişlikli tipler (`uint64_t`...); `long` boyutuna güvenilmez.
- Seri port (COM1) temel debug kanalıdır.

## Ortam
- **WSL2.** gcc 15.2, binutils 2.46, nasm 3.01, QEMU 10.2.1, gdb 17.1, dosfstools 4.2, mtools 4.0.49;
  aarch64: `gcc-aarch64-linux-gnu`, `binutils-aarch64-linux-gnu`, `qemu-system-arm` (`qemu-aarch64` kullanıcı modu yok:
  aarch64 programları ana makinede çalıştırılamaz). Pi firmware'i ilk `make ARCH=aarch64 sdcard`'da `curl` ile iner.
- QEMU `raspi4b`: `-kernel`'i `0x80000`'a yükleyip EL2'de başlatır (firmware'i taklit eder); PL011 için CR'de
  UARTEN/TXE açılmalı; SD kart EMMC'de (`0xFE300000`); PCIe/xHCI yok. RAM 1 GiB altı, açılış sonrası ≈949 MiB boş.
  Gerekenler: `gcc binutils nasm make qemu-system-x86 dosfstools mtools`;
  font gerekince `console-setup-linux` (`/usr/share/consolefonts/Lat15-Terminus16.psf.gz`; Türkçe ğ/ı/İ için Lat15-* veya Uni2-*, Lat2-*'de yok).
- gnu-efi ve OVMF **artık gerekmez**.
- `/dev/kvm` yazılabilir değil (kullanıcı `kvm` grubunda değil) → QEMU TCG ile çalışır. KVM için: `sudo usermod -aG kvm $USER` + WSL'i yeniden başlat.
- QEMU ölçümleri (`pc`, 256M, 2026-11-26): VBE 1024×768×32, pitch 4096, framebuffer `0xFD000000`; E820 7 bölge,
  255 MiB kullanılabilir, açılış sonrası ≈245 MiB boş; `q35`'te de açılıyor (9 bölge, disk yok).
  Kernel ≈ 100 KiB (sınır: stage1'in yükleme tamponu ≈ 575 KiB). NX işlemcide destekleniyor ve etkin.
- Kaynak notu: OSDev wiki otomatik isteklere 403 veriyor; ATA ayrıntıları xv6 `ide.c` ve QEMU belgesinden, FAT
  yerleşimi Wikipedia "Design of the FAT file system" ve `mkfs.fat` çıktısıyla, derleyici tasarımı chibicc README ve
  c4 kaynağıyla doğrulandı (kod alınmadı).
- Görsel kontrol: parlak renkler küçük ölçekte beyaz gibi görünür; şüphede PNG piksel değerine bak.

## Raspberry Pi 4 (gerçek donanım — 2026-12-12'de açıldı)
Claude yalnızca `build/` altında dosya üretir; SD karta **kullanıcı** yazar.
1. `make ARCH=aarch64 sdcard` → `build/aarch64/sdcard.img` (firmware dahil). Karta yazma: Windows'ta Raspberry Pi
   Imager ("Use custom") ya da Linux'ta `sudo dd if=build/aarch64/sdcard.img of=/dev/sdX bs=4M conv=fsync`
   (`sdX`'i `lsblk` ile **dikkatle** seç: yanlış disk silinir).
2. Seri bağlantı: **3.3 V** USB-TTL dönüştürücü (5 V Pi'yi bozar). Pi pin 6 = GND, pin 8 = GPIO14 (TX) → dönüştürücünün
   RX'i, pin 10 = GPIO15 (RX) → dönüştürücünün TX'i. Terminal: 115200 baud, 8N1, akış denetimi yok
   (`picocom -b 115200 /dev/ttyUSB0`, Windows'ta PuTTY). WSL2'de USB aygıtı için `usbipd-win` gerekir
   (`usbipd attach --wsl --busid ...`).
3. HDMI ekran isteğe bağlı (çıktı hem ekranda hem seri portta). Klavye: Pi'ye takılı USB klavye ya da seri terminal.
4. Hızlı deneme döngüsü: `config.txt`'de `kernel=loader.img` satırını aç; Pi açılınca "loader: ready" der;
   PC'de `make ARCH=aarch64 send DEV=/dev/ttyUSB0` yeni çekirdeği gönderir (terminal programı o sırada kapalı olmalı).
   Kullanıcının kartında bu satır kapalı: kart 2026-12-24'te balenaEtcher ile tam imajla yazıldı (Imager bu okuyucuyla
   yazamadı; `\\wsl.localhost` yolundan da okuyamadı: imajı önce Masaüstüne kopyala).
5. Kullanıcının düzeni: kart Windows'ta USB okuyucuyla yazıldı; USB-TTL (CH343) Windows'ta **COM9**. usbipd kurulu
   değil: Claude COM9'u WSL'den `powershell.exe` + `System.IO.Ports.SerialPort` ile okur/yazar ve çekirdeği aynı
   protokolle (`send-kernel.sh` biçimi) gönderir. Güç: telefon şarjı (firmware gerilim düşüşü bildirmedi).
   Monitör/klavye yokken Pi PuTTY ile kullanılır (Serial, COM9, 115200, flow control **None**, UTF-8); COM9'u aynı
   anda tek program açabilir.
