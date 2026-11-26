# 02 — Boot süreci: BIOS'tan long mode'a (teknik rehber)

Bu belge yeni açılış zincirinin **nasıl çalıştığını ve neden öyle yapıldığını** anlatır.
Buradaki her adım QEMU 8.2 (SeaBIOS 1.16) üzerinde, projenin mevcut kernel'iyle **gerçekten çalıştırılıp
doğrulanmıştır** (`referans/` klasörü). "Doğrulandı" yazan yerler bu denemelerin sonucudur;
gerçek donanımda **denenmemiştir**.

Okuma sırası: önce §1-§2 (büyük resim ve karar), kod yazarken §5-§8.

---

## 1. Büyük resim

```
 Güç açıldı
    │  BIOS (QEMU'da SeaBIOS) kendini sınar, diskin 0. sektörünü okur
    ▼
 ┌─────────────────────────────────────────────────────────────┐
 │ STAGE 1  (512 bayt, 0x7C00)          16-bit REAL MODE       │
 │  diskten Stage 2'yi 0x7E00'a, kernel'i 0x10000'a okur       │
 └──────────────────────────────┬──────────────────────────────┘
                                ▼
 ┌─────────────────────────────────────────────────────────────┐
 │ STAGE 2  (0x7E00)                    16-bit REAL MODE       │
 │  CPU 64-bit mi? → A20 aç → bellek haritası (E820)           │
 │  → grafik modu + framebuffer adresi (VBE)                   │
 │  (BIOS çağrıları yalnızca burada çalışır; bu yüzden hepsi   │
 │   protected mode'dan ÖNCE yapılır)                          │
 ├─────────────────────────────────────────────────────────────┤
 │                                      32-bit PROTECTED MODE  │
 │  GDT yükle → kernel'i 1 MiB'a kopyala → sayfa tabloları     │
 ├─────────────────────────────────────────────────────────────┤
 │                                      64-bit LONG MODE       │
 │  PAE + EFER.LME + CR0.PG → far jump → RDI = boot_info       │
 └──────────────────────────────┬──────────────────────────────┘
                                ▼
 KERNEL  _start (0x100000, entry.asm) → kernel_main(struct boot_info *)
```

Neden üç mod? x86 işlemci güç açıldığında 1978'in 8086'sı gibi (16-bit real mode) başlar.
64-bit moda doğrudan atlanamaz: real → protected → long sırası gerekir (long mode için
sayfalama zorunludur, sayfalama için de protected mode gerekir).
Her moda geçiş, öğrenilmesi gereken ayrı bir işletim sistemi kavramıdır; proje bunu bilerek **görünür** bırakır.

---

## 2. Karar: neden BIOS + kendi yükleyicimiz?

İstek: UEFI kütüphanesi (gnu-efi) gitsin, yerine başka kütüphane gelmesin; sistem sade ve anlaşılır olsun.

| Seçenek | Karar | Gerekçe |
|---|---|---|
| **Eski BIOS + kendi 2 aşamalı yükleyici (NASM)** | ✅ seçildi | Dış bağımlılık yok. Gerçek bir işletim sisteminin geçtiği her adım (real→protected→long mode, bellek haritası, framebuffer) kodda görünür. QEMU'nun varsayılan firmware'i (SeaBIOS) bunu doğrudan çalıştırır; OVMF/ayrı firmware dosyası gerekmez. |
| UEFI, ama kütüphanesiz (kendi EFI tip tanımları) | ❌ | Kütüphane yerine yüzlerce satırlık elle yazılmış EFI başlıkları, GUID'ler, PE/COFF derleme zinciri (mingw/clang) gerekir. Sadelik hedefine ters; asıl işletim sistemi adımlarını UEFI jargonu gölgeler. |
| GRUB / Multiboot / Limine | ❌ | "Hazır bootloader kullanılmaz" kuralına ve "başka kütüphane gelmeyecek" isteğine aykırı. Boot adımlarını gizler. |
| QEMU `-kernel` ile doğrudan yükleme | ❌ | Bootloader'ı tamamen atlar; öğretici değil, gerçek donanıma taşınmaz. |
| 32-bit (i686) kernel | ❌ | Mevcut 64-bit kernel'i (uint64_t, kprintf, boot_info) bozar; 64-bit bölme için libgcc gerekir. |

**Dürüst artıları/eksileri (tez için not):**
- ➕ Dış kütüphane/araç zinciri yok: yalnızca `gcc`, `ld`, `nasm`, `objcopy`, `qemu`.
- ➕ Her adım görünür ve tek tek doğrulanabilir.
- ➖ Yükleyici kod satırı **belirgin azalmadı**: UEFI yükleyici ≈385, yeni yükleyici ≈374 yorumsuz satır (ölçüm komutu `docs/06` §6). Kazanç boyut değil **anlaşılırlık ve bağımsızlık**.
- ➖ Yeni PC'lerin çoğunda eski BIOS (CSM) yok; sistem **QEMU/VirtualBox/VMware/Bochs ve eski PC'lerde** çalışır. Gerçek yeni donanım UEFI ister. Bu bilinçli bir kapsam sınırıdır.
- ➖ Raspberry Pi planı etkilenmez ama askıdadır: Pi'nin kendi açılış yolu olduğundan (BIOS yok) ileride ayrı bir yükleyici aynı `boot_info`'yu dolduracaktır.

---

## 3. BIOS'un bize bıraktığı durum

(OSDev: *Boot Sequence*)
- Disk 0. sektörün 510-511. baytları `0x55 0xAA` ise BIOS sektörü **0x7C00**'a yükler ve oraya atlar.
- **DL** = açılış sürücüsü numarası (genelde `0x80` = ilk sabit disk). Başka hiçbir register'a güvenilmez
  (SP bile geçersiz olabilir) → Stage 1 ilk iş segmentleri ve yığını kurar.
- İşlemci 16-bit real mode'dadır. Adres = `segment * 16 + offset`; erişilebilir bellek ~1 MiB'dır.
- BIOS kesmeleri (INT 10h ekran, 13h disk, 15h bellek) yalnızca real mode'da çalışır.

---

## 4. Bellek yerleşimi (doğrulandı)

Fiziksel adresler. "Kernel" 1 MiB'ın üstündedir.

| Adres | Boyut | İçerik | Ömür |
|---|---|---|---|
| `0x0000–0x04FF` | 1.25 KiB | Kesme vektör tablosu (IVT) + BIOS veri alanı (BDA) | Dokunma (real mode'da lazım) |
| `0x1000–0x6FFF` | 24 KiB | Sayfa tabloları: PML4 `0x1000`, PDPT `0x2000`, 4×PD `0x3000–0x6FFF` | Kernel kendininkini kurana kadar |
| `0x7000–0x7BFF` | 3 KiB | Stage 1/2 yığını (üstten aşağı, `SP=0x7C00`) | Geçici |
| `0x7C00–0x7DFF` | 512 B | Stage 1 | Geçici |
| `0x7E00–0x8DFF` | 4 KiB | Stage 2 (şu an 843 bayt kullanıyor) | Geçici |
| `0x9000–0x9FFF` | 4 KiB | **`boot_info`** (+ E820 listesi, en çok 128 girdi) | Kernel kopyalayana kadar |
| `0xA000–0xA2FF` | 768 B | VBE bilgi blokları (geçici tampon) | Stage 2 bitince serbest |
| `0x10000–0x9FBFF` | ≤ 575 KiB | Kernel'in geçici yükleme tamponu | Kopyalamadan sonra serbest |
| `0x9FC00–0xFFFFF` | — | EBDA, video belleği, BIOS ROM | **Hiç dokunma** |
| `0x100000–` | — | **Kernel** (düz binary, `_start` ilk bayt) | Kalıcı |

Kernel'in fiziksel bellek yöneticisi (ileride) alt 1 MiB'ın **tamamını** "kullanılmaz" saymalıdır:
`boot_info` ve sayfa tabloları hâlâ orada.

---

## 5. Disk düzeni (dosya sistemi yok)

```
sektör 0            Stage 1  (512 bayt)
sektör 1..4         Stage 2  (STAGE2_SECTORS = 4 sektör, sabit; kod ~850 bayt, kalanı sıfır dolgu)
sektör 5..          Kernel   (kernel.bin, KERNEL_SECTORS sektör)
```

- Parça boyutları derleme anında Makefile'dan `nasm -DSTAGE2_SECTORS=.. -DKERNEL_SECTORS=..` ile verilir.
  Böylece FAT gibi bir dosya sistemi okumak gerekmez. (Dosya sistemi sonraki bir aşamadır; bkz. `docs/04`.)
- İmaj `truncate -s %1M` ile en az 1 MiB yapılır (bkz. §10, q35 tuzağı).

---

## 6. Stage 1 — boot sektörü (`boot/stage1.asm`)

Görevi tek cümle: **diskten Stage 2'yi ve kernel'i belleğe okuyup Stage 2'ye atlamak.**

1. `cli`; `DS=ES=SS=0`, `SP=0x7C00`; `DL`'yi sakla.
2. İki kez `read_sectors` çağır: (LBA 1, Stage 2 boyutu → `0x7E00`) ve (LBA 1+S, kernel boyutu → `0x1000:0x0000` = `0x10000`).
3. `jmp 0x0000:0x7E00`.
4. Sektörü `times 510-($-$$) db 0` + `dw 0xAA55` ile bitir. (510 baytı aşarsa NASM hata verir: bu iyi bir güvenlik ağıdır.)

**Disk okuma: INT 13h, AH=42h (LBA, genişletilmiş okuma).** `DS:SI` bir *Disk Address Packet* (DAP) gösterir (16 bayt):

| Ofset | Boyut | Anlam |
|---|---|---|
| 0 | 1 | Paket boyutu = `0x10` |
| 1 | 1 | 0 |
| 2 | 2 | Okunacak sektör sayısı (bazı BIOS'larda en çok 127) |
| 4 | 2+2 | Hedef **offset**, sonra **segment** (sıra önemli!) |
| 8 | 8 | Başlangıç LBA (64-bit) |

Dönüş: `CF=1` ise hata (`AH` = hata kodu). `DL` = sürücü numarası.

Tuzaklar:
- **Büyük okumaları parçala.** Kodda 64 sektörlük (32 KiB) parçalar var: 32 KiB'lık parça 64 KiB sınırını geçmez, "127 sektör" sınırına da takılmaz. Segment her parçada `0x800` ilerler (32 KiB / 16).
- INT 13h `AX`/`DX`'i bozar → döngü değişkenlerini yığında sakla.
- OSDev'in *Beginner Mistakes* sayfasına göre en sık önyükleme hatalarından biri **diskten çok az sektör okumaktır**: boyutlar elle değil, derleyici/Makefile tarafından hesaplanmalı (yapıldı).
- Yalnızca `INT 13h AH=42h` kullanıldı (eski CHS yok). Eski BIOS'larda uzantı olmayabilir; ilk çağrıdan önce destek yoklaması (`AH=41h`) yapmak gerçek donanım için güvenli olur (kodda yok, sadelik için; QEMU/SeaBIOS destekler). *Bu satırın ayrıntıları OSDev'in INT 13h sayfasından doğrulanamadı — sayfa açılmadı.*

---

## 7. Stage 2 — adım adım (`boot/stage2.asm`)

### 7.1 CPU 64-bit çalıştırabiliyor mu?
`CPUID` işlevi `0x80000000` ≥ `0x80000001` mi, sonra `0x80000001` çıktısında **EDX bit 29 (LM)** = 1 mi? Değilse mesaj yaz ve dur.
(OSDev tam bir CPUID varlık testi de önerir — EFLAGS.ID bitini çevirmek; 64-bit CPU'larda CPUID her zaman vardır, bu yüzden sadeleştirildi.)

### 7.2 A20 hattı
Eski 8086 uyumluluğu için 20. adres biti kapalı gelebilir; kapalıyken `0x100000` adresi `0x000000`'a sarar ve 1 MiB üstü kullanılamaz.
- **Test:** `0x000500` ve `0x100500` (`FFFF:0510`) adreslerine farklı değer yaz; aynı bayt görünüyorsa A20 kapalıdır. Test sonrası eski değerleri geri yaz.
- **Kodda uygulanan sıra:** test → kapalıysa **BIOS `INT 15h AX=2401h`** → test → kapalıysa **Fast A20 (port 0x92: `bit1=1`, `bit0=0`)** → test → olmadıysa hata. `bit0` sistemi sıfırlar, **0 kalmalı**.
- **OSDev'in önerdiği tam sıra** (A20 Line sayfası, doğrulandı): test → BIOS INT 15h (dönüş durumu yok sayılır) → test → **klavye denetleyicisi (8042, portlar 0x64/0x60)** → zaman aşımlı test → **Fast A20 en sona** (bazı sistemlerde güvenilmez, yan etkisi olabilir, örn. ekranın kararması) → zaman aşımlı test → vazgeç.
  **Bilinçli sadeleştirme:** 8042 yöntemi koda eklenmedi; QEMU'da BIOS yöntemi yeter. **Gerçek donanımda A20 açılmazsa ilk eklenecek şey 8042 yöntemidir.**
- Sonuç her zaman **testle** doğrulanır, çağrının "başarılı" dönmesiyle değil.

### 7.3 Bellek haritası: INT 15h, EAX=0xE820
BIOS, RAM'in hangi bölgelerinin kullanılabilir olduğunu söyleyen bir liste verir. Her çağrı **bir** bölge döndürür.

| Yazmaç | Giriş | Çıkış |
|---|---|---|
| `EAX` | `0xE820` | `0x534D4150` ("SMAP") |
| `EDX` | `0x534D4150` | |
| `EBX` | `0` (ilk çağrı) / önceki dönüş | sonraki bölge işareti; **`0` ise liste bitti** |
| `ECX` | `24` | yazılan bayt (20 veya 24) |
| `ES:DI` | hedef tampon | |
| `CF` | | 1 ise liste bitti/destek yok |

Girdi (24 bayt): `base` u64, `length` u64, `type` u32, `ACPI ek öznitelik` u32.
Tipler: **1** kullanılabilir RAM, **2** ayrılmış, **3** ACPI geri kazanılabilir, **4** ACPI NVS, **5** bozuk bellek. Listede olmayan her yer = tip 2.

Tasarım kararı: girdiler **doğrudan `boot_info.mem_map[]` içine** yazılır (24 bayt = `struct mem_region`); dönüştürme kodu yok. (UEFI yükleyicide ~100 satır dönüştürme/birleştirme vardı.)

Tuzaklar (OSDev *Detecting Memory (x86)*):
- Liste **sıralı olmayabilir**, girdiler **çakışabilir**, uzunluğu **0** olan girdiler olabilir (kodda atlanıyor), sınırlar sayfa hizalı olmayabilir.
  Sıralama/birleştirme/hizalama **kernel'in fiziksel bellek yöneticisinin işidir** (C'de yazmak çok daha kolaydır).
- **ACPI 3.0 ek öznitelik:** bit 0 **temizse** girdi yok sayılmalıdır (OSDev bunu bir uyumluluk sorunu olarak anar, çünkü birçok OS kontrol etmez). Kodda şimdilik bu bit denetlenmiyor; fiziksel bellek yöneticisi yazılırken (`docs/04` Aşama 7) eklenmeli.
- Bazı BIOS'lar `EAX/ECX/EDX`'i bozar: her çağrıdan önce yeniden yükle.
- Çağrıdan önce ek öznitelik alanına `1` yazılır; BIOS yalnızca 20 bayt yazarsa alan geçerli kalsın diye.
- QEMU'da doğrulanan çıktı (`pc`, 256M): **7 bölge** — `0x0–0x9FC00` kullanılabilir (639 KiB); `0x9FC00` (1 KiB), `0xF0000` (64 KiB) ayrılmış; `0x100000`'dan başlayan **0x0FEE0000 bayt ≈ 254,9 MiB kullanılabilir**; `0xFFE0000` (128 KiB) ve `0xFFFC0000` (256 KiB) ayrılmış; son bölge `0xFD00000000`'dan 12 GiB'lık "ayrılmış" PCI penceresidir (RAM değil). `-machine q35`'te **9 bölge** çıkar; sayı makineye göre değişir, kodun sabit sayı varsaymaması gerekir.

### 7.4 Grafik modu: VBE (INT 10h, AX=4F00h/4F01h/4F02h)
UEFI'de GOP'un işini BIOS'ta VBE yapar. Akış:
1. **4F00:** `ES:DI` = 512 baytlık tampon, başına `"VBE2"` yaz. `AX=0x004F` dönerse başarılı. Ofset 14'te **mod listesine far işaretçi** (offset, segment); liste `0xFFFF` ile biter.
2. Her mod için **4F01** (`CX`=mod, `ES:DI`=256 bayt): ModeInfoBlock.
3. Uygun modu seç → **4F02** (`BX` = mod | `0x4000` — bit 14 doğrusal framebuffer).

ModeInfoBlock ofsetleri (doğrulandı):

| Ofset | Alan | Not |
|---|---|---|
| 0 (u16) | ModeAttributes | bit0 desteklenir, bit4 grafik, **bit7 doğrusal framebuffer** → `& 0x91 == 0x91` |
| 16 (u16) | BytesPerScanLine | **pitch**: satır adresi için genişlik×4 değil bunu kullan |
| 18 / 20 (u16) | Genişlik / Yükseklik | |
| 25 (u8) | BitsPerPixel | 32 aranıyor |
| 27 (u8) | MemoryModel | 6 = doğrudan renk (RGB) |
| 31 / 32 (u8) | Kırmızı: boyut / konum | `boot_info`'da sıra (shift, size): `xchg al, ah` |
| 33 / 34, 35 / 36 | Yeşil, Mavi: boyut / konum | |
| 40 (u32) | **PhysBasePtr** | framebuffer fiziksel adresi (QEMU: `0xFD000000`) |

Kararlar ve sınırlar:
- İstenen mod sabit: **1024×768×32** (`VBE_WIDTH/HEIGHT`). Mod bulunamazsa `boot_info.fb.base = 0` kalır; kernel bunu zaten ele alıyor (yalnızca seri port). QEMU'nun varsayılan VGA'sında 1024×768×32 mevcut (doğrulandı).
- Piksel renk sırasını **varsayma**; maske/konum alanlarını kullan (QEMU: B8G8R8 → R/G/B kaydırma 16/8/0).
- **Mod ayarlandıktan sonra BIOS yazı yazdırma (INT 10h 0Eh) görünmez.** Bu yüzden `set_video_mode` en son çağrılır.
- Gerçek donanımda bazı BIOS'larda 32 bpp mod olmayabilir (24 bpp gelir); `fb.c` yalnızca 32 bpp destekler. İleride fallback gerekirse seçim mantığı genişletilir.
- OSDev *VESA Video Modes* (doğrulandı): bazı BIOS'lar mod ayarı sırasında protected mode'a geçip GDT'yi sıfırlayabilir (sayfa QEMU 2.2.x'te gördüğünü söyler) → `lgdt` modları ayarladıktan **sonra** yapılır.
- Aynı sayfa: bir modun listede olması monitörün onu desteklediğini göstermez (VM'lerde sorun değil, gerçek donanımda 1024×768 genelde güvenlidir ama garanti yok); piksel biçimini maske/konum alanlarından oku; **video belleğinden okuma çok yavaştır** (ileride arka tampon kullan, framebuffer'dan okuma); eski sabit mod numaralarına (`0x0118` gibi) güvenme, mod listesini tara (kodda böyle).

### 7.5 GDT (4 tanımlayıcı)

| Seçici | Değer | Anlam |
|---|---|---|
| `0x00` | `0` | Boş tanımlayıcı (zorunlu) |
| `0x08` | `0x00CF9A000000FFFF` | 32-bit kod, taban 0, sınır 4 GiB (G=1, D=1) |
| `0x10` | `0x00CF92000000FFFF` | Veri (okunur/yazılır) |
| `0x18` | `0x00AF9A000000FFFF` | **64-bit kod** (G=1, **L=1**, D=0) |

Long mode'da taban/sınır yok sayılır; belirleyici olan erişim baytı ve **L biti**'dir. Kod seçicisinde `L=1` iken `D` mutlaka `0` olmalıdır.

### 7.6 Protected mode'a geçiş
`cli` → `lgdt` → `CR0.PE=1` → `jmp 0x08:protected_mode` (far jump, CS'yi 32-bit tanımlayıcıyla yükler) → `DS/ES/FS/GS/SS = 0x10`.
Kesmeler **kapalı kalır** (henüz IDT yok).

### 7.7 Kernel'i 1 MiB'a taşı
Real mode 1 MiB'ı göremez, protected mode'da BIOS çağrısı yapılamaz. Bu yüzden: real mode'da `0x10000`'a oku, protected mode'da `rep movsd` ile `0x100000`'a kopyala. (Bu, 1 MiB üstüne BIOS'la okuyamadığımız için kullanılan yaygın bir çözümdür; OSDev *Rolling Your Own Bootloader* sayfası da A20'nin 1 MiB üstü için gerekli olduğunu söyler.)
**Sınır:** kernel dosyası en çok ≈575 KiB (`0x10000`–`0x9FBFF`). Şimdiki boyut 28 KiB. Aşılırsa seçenekler: (a) daha çok parça + araya mod geçişleri, (b) protected mode'da ATA PIO sürücüsüyle diskten doğrudan 1 MiB'a okumak. Şimdilik **yapma**.

### 7.8 Sayfa tabloları: ilk 4 GiB birebir eşleme
64-bit mod sayfalama olmadan çalışmaz. Dört seviyeli yapı (her tablo 4 KiB, 512 girdi × 8 bayt):

```
CR3 ─► PML4[0] ─► PDPT[0..3] ─► PD0..PD3 (her biri 512 girdi) ─► 2 MiB'lık sayfalar
        0x1000      0x2000        0x3000..0x6FFF                 toplam 2048 × 2 MiB = 4 GiB
```
- Girdi bayrakları: `0x3` = Present|RW (üst seviyeler), `0x83` = Present|RW|**PS** (bit 7: bu girdi doğrudan 2 MiB sayfa).
- Sanal adres = fiziksel adres (identity map). Kernel `0x100000`'da, framebuffer `0xFD000000`'da; ikisi de eşlenir.
- 4 GiB'ı 2 MiB sayfalarla eşlemek 24 KiB tablo + 2048 girdilik tek döngüdür.
- **Bilinen kısıt:** bütün sayfalar "write-back" önbellekli; framebuffer gibi cihaz belleği için yanlıştır (QEMU'da sorun çıkarmaz, gerçek donanımda yavaş/yanlış olabilir). Kernel kendi sayfa tablosunu kurduğunda (Aşama "Sanal bellek", `docs/04`) framebuffer'ı PCD/PAT ile eşlemelidir. Şimdilik yapma.

### 7.9 Long mode'a geçiş (sıra önemli)
1. `CR4.PAE` (bit 5) = 1 — 64-bit sayfalama PAE biçimini kullanır.
2. `CR3` = PML4 fiziksel adresi.
3. `IA32_EFER` MSR (`0xC0000080`) bit 8 **LME** = 1 (`rdmsr` / `or` / `wrmsr`).
4. `CR0.PG` (bit 31) = 1 → bu anda işlemci *compatibility* alt moduna girer (`EFER.LMA` otomatik 1 olur).
5. `jmp 0x18:long_mode` → 64-bit kod seçicisi, tam 64-bit mod.

Sonra: `DS/ES/SS = 0x10`, `FS/GS = 0`, `RDI = BOOT_INFO`, `jmp 0x100000`.

### 7.10 Kernel'e atlarken sözleşme
- Kesmeler kapalı, sayfalama açık (ilk 4 GiB birebir eşlenik), **RDI = `struct boot_info *` (`0x9000`)**.
- Yığın hâlâ bootloader'ınki; kernel (`entry.asm`) hemen kendi yığınına geçer.
- GDT ve sayfa tabloları bootloader'ınkidir; kernel Aşama 5'te kendininkini kurar (o zamana kadar bu belleğe dokunma).

---

## 8. `boot_info` sözleşmesi (sürüm 2)

Dosya: `include/boot_info.h`. Bayt ofsetleri `boot/stage2.asm`'deki `BI_*` sabitleriyle **aynı** olmalıdır.
`kernel/main.c` başındaki `_Static_assert`'ler uyuşmazlığı **derleme anında** yakalar (doğrulandı). Yapıyı değiştirirsen ikisini birlikte değiştir ve `BOOT_INFO_VERSION`'ı artır.

| Ofset | Alan | Kim yazar |
|---|---|---|
| 0 | `magic` ("BOOTINFO") | stage 2 |
| 8 | `version` (=2) | stage 2 |
| 16 | `fb.base` (u64) | VBE `PhysBasePtr` |
| 24 | `fb.size` (u64) | pitch × yükseklik |
| 32 / 36 / 40 / 44 | `fb.width / height / pitch / bpp` (u32) | VBE |
| 48 / 50 / 52 | `fb.red / green / blue` : (shift, size) | VBE |
| 56 | `mem_region_count` (u64) | E820 döngüsü |
| 64 | `mem_map[]` — 24 baytlık E820 girdileri | **BIOS doğrudan yazar** |

Kernel tarafı (tip kodları E820 ile aynı): `MEM_USABLE=1, MEM_RESERVED=2, MEM_ACPI_RECLAIMABLE=3, MEM_ACPI_NVS=4, MEM_BAD=5`.
UEFI'ye özgü eski tipler (`MEM_MMIO`, `MEM_BOOTLOADER_RECLAIMABLE`, `MEM_KERNEL`), `acpi_rsdp`, `dtb`, `kernel_phys_*` alanları **kaldırıldı** (kernel kendi konumunu linker sembollerinden bilir).

**ACPI RSDP** artık bootloader tarafından verilmez; gerekirse (APIC/SMP aşamasında) kernel, `"RSD PTR "` imzasını EBDA'nın ilk KiB'ında ve `0xE0000–0xFFFFF` arasında 16 bayt hizasında arayarak C'de bulur. Şimdilik yapma.

---

## 9. Kernel tarafında gereken değişiklikler

- **Düz binary:** `kernel.elf` → `objcopy -O binary` → `kernel.bin`. ELF ayrıştırıcı **gerekmez** (UEFI yükleyicideki `elf.h` + yükleme kodu gider). `kernel.elf` GDB sembolleri için derlemede kalır.
- **`_start` imajın ilk baytı olmalı:** bootloader doğrudan `0x100000`'a atlar. `entry.asm`'de bölüm `.text.entry` yapılır, `linker.ld` bunu `.text`'in en başına koyar. (Bu olmazsa atlama rastgele bir fonksiyona düşer: eski Makefile'da `.asm` nesneleri en sona bağlanıyordu.)
- **`PHDRS` bloğu silinir:** düz binary'de program başlığı yoktur.
- **`.bss`:** `objcopy -O binary` `.bss`'i dosyaya koymaz; `entry.asm` zaten `__bss_start..__bss_end` arasını sıfırlıyor. Bu, yeni düzende **zorunlu**.
- `entry.asm`/`main.c`/`boot_info.h` içindeki UEFI'ye ait yorumlar ve `MEM_*` tipleri güncellenir.
- Kernel'in ortak kısmı (kprintf, string, utf8, font, fb, fbcon, panic, selftest) **değişmez** — referans denemede 85/85 selftest geçti.
- **Dürüst uyarı (OSDev'den, doğrulandı):** *Beginner Mistakes* sayfası düz binary kullanmayı ve cross-compiler'sız derlemeyi "basit kısayol" sayıp "şüphede muhafazakâr olanı seç" der; *GCC Cross-Compiler* sayfası ana makine derleyicisinin ana işletim sistemini varsaydığını belirtir. Bu projede **bilinçli olarak** düz binary + sistem `gcc` seçildi (sadelik; ELF ayrıştırıcı yok). Riski azaltan önlemler: `-ffreestanding`, `-nostdinc` (libc başlığı sızmaz), kernel kendi `string.c`'sini kullanır, `kernel.elf` GDB için saklanır. Sorun çıkarsa (garip bağlama/kırmızı bölge/SSE hataları) ilk şüpheli ana derleyicinin varsayılanlarıdır → `docs/05`.

---

## 10. Doğrulanmış sınırlar ve tuzaklar

| Konu | Bulgu |
|---|---|
| Stage 1 boyutu | ≤ 510 bayt (+ imza). Aşarsa NASM hata verir. |
| Stage 2 boyutu | 4 sektör ayrıldı, ~850 bayt kullanılıyor. `0x7E00 + boyut` en çok `0x8FFF`'e kadar (üstünde `boot_info` var). Aşarsa NASM `TIMES value is negative`. |
| Kernel boyutu | ≤ ≈575 KiB (§7.7). |
| E820 | En çok 128 girdi saklanır (`0x9040–0x9C3F`). QEMU 7 girdi verir. |
| **q35 + küçük imaj** | QEMU `-machine q35` altında SeaBIOS, **~256 KiB'tan küçük** imajı okuyamaz (`Boot failed: could not read the boot disk`); 512 KiB ve üstü çalıştı. Varsayılan `pc` makinesinde sorun yok. **Çözüm:** Makefile imajı 1 MiB'a tamamlar (`truncate -s %1M`). Doğrulandı. |
| Test edilen makineler | `pc` (varsayılan), `q35`, `-cpu max` → hepsi çalıştı. KVM sandbox'ta denenemedi (kullanıcı WSL2'de `/dev/kvm` yazılabilirse `run.sh` otomatik kullanır). |
| Gerçek donanım | **Denenmedi.** CSM'li eski PC'de USB/diske `dd` ile yazılarak denenebilir; bunu **kullanıcı** yapar (Claude gerçek diske yazmaz). |
| GDB | Kernel'de `break` yerine **`hbreak kernel_main`** kullan (bkz. `docs/05`). |
| Kesmeler | Açılışta kapalı; kernel IDT kurana kadar `sti` yok. |
| NX / WP | Kapalı. Sayfa izinleri (kod RO, veri NX) Aşama "Sanal bellek"e kadar yok. |

---

## 11. Kaynaklar (bu belgenin dayandığı)

Ayrıntılı liste, doğrulama durumu ve ne için kullanılacağı: **`docs/03-kaynaklar.md`**.
Bu belgede doğrudan kullanılanlar: OSDev *Rolling Your Own Bootloader*, *A20 Line*, *Detecting Memory (x86)*, *VESA Video Modes*, *Setting Up Long Mode*, *Beginner Mistakes*, *Kernel Debugging*, *QEMU*; QEMU gdbstub belgesi; rust-osdev/bootloader ve toy_x64_bootloader (mimari karşılaştırma için; kod kopyalanmaz). Intel SDM Cilt 3A ve AMD64 APM Cilt 2 asıl referanstır.
