# 09 — Karar günlüğü ve aşama notu şablonu

> **Bu belge sonra kullanılmak üzere eklenmiştir.** İki işi vardır:
> 1. **Karar günlüğü:** Önemli mimari kararlar, nedenleri ve alternatifleriyle **tek yerde**. (Pintos'un "tasarım belgesi" fikri, `docs/07` §1.1.)
> 2. **Aşama notu şablonu:** Her aşama bitince kısa bir yazı → tez bölümünün ham maddesi.

## 1. Nasıl kullanılır
- Yeni bir önemli karar (mimari, veri yapısı, araç, kapsam) çıktığında **önce** `docs/08` §8'deki akışı uygula, sonra aşağıdaki biçimle günlüğe **ekle** (en alta).
- Eski karar değişirse **silme**; durumunu "Yerine geçildi (K12)" yap ve yenisini yaz. Tez için kararların tarihçesi değerlidir.
- Durum değerleri: **Önerildi** (kullanıcı onayı bekliyor) · **Kabul** · **Yerine geçildi** · **Reddedildi**.
- Claude, kullanıcı onaylamadığı bir kararı "Kabul" yazmaz.

## 2. Girdi şablonu
```
### K<n> — <karar başlığı>
- Tarih / Durum: <YYYY-AA-GG> / <Önerildi|Kabul|...>
- Soru: <tek cümle>
- Seçenekler: (A) ... (B) ... (C) ...
- Karar: <seçilen> — <tek cümle gerekçe>
- Neden: <3-5 madde; kriterler: anlaşılırlık, kod bütçesi, doğrulanabilirlik, geri dönüş maliyeti>
- Kanıt/kaynak: <docs bölümü, OSDev sayfası, deneme sonucu>
- Sonuçlar ve riskler: <neyi kaybediyoruz, neyi bilerek yapmıyoruz>
- Yeniden değerlendirme zamanı: <hangi aşamada tekrar bakılacak>
```

## 3. Mevcut kararlar

### K1 — Açılış yolu: eski BIOS + kendi iki aşamalı yükleyici
- Tarih / Durum: 2026-11-26 / **Önerildi** (kullanıcı yorumu doğrulaması bekleniyor: "UEFI tamamen kalkıyor, yerine kütüphane yok")
- Soru: UEFI/gnu-efi kalkınca sistem nasıl açılacak?
- Seçenekler: (A) BIOS + kendi 2 aşamalı NASM yükleyici · (B) UEFI'yi kütüphanesiz (kendi EFI başlıkları) · (C) GRUB/Limine/Multiboot · (D) QEMU `-kernel`
- Karar: **A** — dış bağımlılık yok, her açılış adımı kodda görünür.
- Neden: `docs/02` §2 tablosu. Özet: C kuralla yasak; B çok sayıda elle yazılmış EFI tanımı ve PE/COFF zinciri ister; D yükleyiciyi atlar (öğretici değil).
- Kanıt: referans uygulama `pc`, `q35`, `-cpu max` ile açıldı, `selftest 85/85` (`referans/`).
- Sonuçlar ve riskler: yükleyici satır sayısı belirgin azalmadı (≈385 → ≈374); yeni PC'lerde BIOS (CSM) olmayabilir; gerçek donanım denenmedi.
- Yeniden değerlendirme: gerçek donanım ihtiyacı çıkarsa; Raspberry Pi kararında.

### K2 — Kernel biçimi: düz binary (ELF değil)
- Tarih / Durum: 2026-11-26 / Önerildi
- Soru: Yükleyici kernel'i hangi biçimde yükleyecek?
- Seçenekler: (A) düz binary, `0x100000`'a kopyala · (B) ELF, yükleyicide ayrıştırıcı
- Karar: **A** — ELF ayrıştırıcı gerekmez, yükleyici küçülür.
- Neden: `_start` imajın ilk baytı (`.text.entry`), `.bss` kernel girişinde sıfırlanır (`docs/02` §9).
- **Dürüst risk:** OSDev "Beginner Mistakes" sayfası düz binary ve cross-compiler'sız derlemeyi "basit kısayol" sayıp muhafazakâr seçimi öneriyor (✅ `docs/02` §9). Biz sadelik için bilerek seçtik; `kernel.elf` GDB için saklanıyor.
- Yeniden değerlendirme: kullanıcı programları için ELF yükleyici gerektiğinde (Aşama 12) — o zaman çekirdeğin kendisi yine düz binary kalabilir.

### K3 — Bellek haritası: BIOS E820 listesi ham olarak `boot_info`'ya
- Durum: Önerildi
- Seçenekler: (A) ham, dönüştürme yok; kernel sıralar/birleştirir · (B) yükleyicide temizle
- Karar: **A** — yükleyici küçük kalır; temizleme C'de yazılır, test edilir (`selftest`).
- Risk: kernel ham listeyi doğru işlemezse hata kernel'de çıkar (sırasız, çakışan, sıfır uzunluklu girdiler, ACPI ek öznitelik bit 0) → `docs/04` Aşama 7 doğrulaması.

### K4 — Kernel adres düzeni: 0x100000'da birebir eşlenmiş (şimdilik)
- Durum: Kabul (mevcut davranış) / **Aşama 8'de yeniden değerlendirilecek**
- Seçenekler: (A) birebir eşleme · (B) üst yarı (higher half)
- Neden A: linker script ve yükleyici basit; üst yarı ek karmaşıklık ister (✅ OSDev *Higher Half x86 Bare Bones* 32-bit örnek).
- Risk: kullanıcı programları Aşama 12'de alt yarıyı isteyecek; bu çakışma kararı o zaman yeniden açar (`docs/04` Aşama 8).

### K5 — Dil ve araç zinciri: C (freestanding) + NASM, sistem gcc, cross-compiler yok
- Durum: Kabul (mevcut)
- Risk: OSDev ana makine derleyicisini önermiyor (✅ *GCC Cross-Compiler*). Önlem: `-ffreestanding -nostdinc -mno-red-zone -mgeneral-regs-only -fcf-protection=none`, kendi `string.c`.
- Yeniden değerlendirme: garip derleyici kaynaklı bir hata çıkarsa (`docs/05` §3.3).

### K6 — libc yok; kendi küçük kütüphane (`kernel/lib/`)
- Durum: Kabul (mevcut) — dış kütüphane kuralı (`CLAUDE.md` kural 1). Yalnızca derleyicinin freestanding başlıkları kullanılır.
- Kapsam notu (ToaruOS'tan çıkarılan dürüstlük, `docs/07` §1.2): **dışarıdan gelenler** açıkça yazılır: gcc, binutils, nasm, make, QEMU ve font dosyası (Terminus, SIL OFL 1.1; `.incbin` ile gömülür). Tezde "sıfırdan" ifadesi bu sınırla birlikte kullanılır.

### K7 — Çekirdek mimarisi: monolitik, tek adres alanı
- Durum: Kabul
- Seçenekler: (A) basit monolitik · (B) mikro çekirdek (MINIX 3, seL4, Redox)
- Karar: **A**. Mikro çekirdek bitirme projesini aşar; öğretici değer ek yük getirir (`docs/07` §3).
- Yeniden değerlendirme: kullanıcı modu ve sistem çağrıları (Aşama 12) çalıştıktan sonra "tez: ileri çalışma" olarak tartışılabilir.

### K8 — Test yöntemi: seri log + ekran görüntüsü + selftest; `isa-debug-exit` ertelendi
- Durum: Kabul
- Karar: Mevcut `run.sh --test` yeterli. `isa-debug-exit` ile çıkış kodu **denendi ve çalışıyor** (QEMU çıkış kodu 33) ama sade kuralı gereği eklenmedi (`docs/08` §2.4).
- Yeniden değerlendirme: test süresi veya hızlı hata yakalama sorun olduğunda.

### K9 — Raspberry Pi / aarch64: askıda
- Durum: **Yerine geçildi (K18)** — 2026-12-06'da model seçildi
- Karar: Pi modeli ve açılış yöntemi belirlenene kadar Pi'ye özgü kod yazılmaz. `boot_info` firmware'den bağımsız tutulur; ileride sürüm 3'te `dtb` eklenir.

### K10 — Bekleme modeli: kanal üzerinde block/wake (xv6 sleep/wakeup)
- Tarih / Durum: 2026-11-26 / Önerildi
- Soru: Klavye girdisi, `wait` gibi olayları bekleyen görev işlemciyi nasıl bırakacak?
- Seçenekler: (A) her olay için ayrı bekleme kuyruğu yapısı · (B) xv6 modeli: görev bir "kanal" adresi üzerinde uyur, olay sahibi aynı adresle uyandırır · (C) meşgul bekleme / hlt döngüsü
- Karar: **B** — ek veri yapısı yok (görev listesi taranır), kayıp uyandırma kesmeler kapalıyken denetlenerek önlenir.
- Neden: en az kod; xv6 kitabında öğretilen yöntem; tek işlemcide kilit = kesmeleri kapatmak.
- Kanıt: `make test` adım 4 (read, Ctrl+C, spawn/wait); elle: arka plandaki okuyucu tuş çalmadı.
- Sonuçlar ve riskler: bir olay o kanaldaki herkesi uyandırır ("gürleyen sürü"): arka plan okuyucusu her tuşta uyanıp yeniden uyur; görev sayısı küçükken önemsiz.
- Yeniden değerlendirme: çok işlemci (SMP) ya da çok sayıda görev gerektiğinde.

### K11 — Program başlatma: spawn + wait (fork/exec değil), zombi ve sahipsiz görevler
- Tarih / Durum: 2026-11-26 / Önerildi
- Soru: Bir program başka bir programı nasıl başlatıp sonucunu alacak?
- Seçenekler: (A) Unix fork + exec + wait · (B) spawn(ad, argüman) + wait(no)
- Karar: **B** — fork adres alanı kopyalamayı (ya da copy-on-write) gerektirir; spawn tek adımda yükler.
- Neden: kod bütçesi; anlatılabilirlik; Windows CreateProcess ve POSIX posix_spawn da bu modeldir.
- Sonuçlar ve riskler: çıkış kodu ebeveyn alana kadar "zombi" saklanır; ebeveynsiz (arka plan) görev bitince hemen toplanır. Argüman tek metin (argv yok). Ön plan, wait süresince çocuğa devredilir (süreç grubu kavramının en sade hali).

### K12 — Dosya sistemi: kendi basit biçimimiz, ardışık bloklar, bütün dosya okuma/yazma
- Tarih / Durum: 2026-11-26 / **Yerine geçildi (K15)**
- Soru: Yazılabilir dosya sistemi hangi biçimde olacak?
- Seçenekler: (A) tar'ı yazılabilir yapmak · (B) FAT16 · (C) kendi biçimimiz: süper blok + 64 girdilik düz tablo + blok bitmap'i, dosyalar ardışık
- Karar: **C** — çekirdek tarafı ~250 satır, her bayt anlatılabilir; aynı biçim sistem bölümünde de kullanıldı, tar kaldırıldı.
- Neden: FAT küme zinciri, 8.3 adlar ve daha çok kod ister; tar'da silme/büyütme kötü. Linux'tan erişim için `tools/fsutil` yeterli.
- Kanıt: `make test` adım 5-6; `fsutil oku` ile ana makinede doğrulama; QEMU yeniden başlatılınca dosya duruyor.
- Sonuçlar ve riskler: dizin, izin yok; dosya bütün olarak yazılır (open/close/tanımlayıcı tablosu yok); ardışık yerleşim zamanla parçalanır (birleştirme yok). Yazma sırası (veri → bitmap → tablo → eski bloklar) yarıda kesilmede dosyayı bozmaz, en kötü blok sızdırır. Disk erişimi kesmeler kapalıyken yapılır.
- Yeniden değerlendirme: büyük dosyalar ya da dizin ihtiyacı çıkarsa.

### K13 — İki disk: açılış diski (her derlemede yenilenir) + kalıcı kullanıcı diski
- Tarih / Durum: 2026-11-26 / Önerildi
- Soru: Kullanıcının yazdığı dosyalar derleme sonrasında nasıl korunacak?
- Karar: kullanıcı bölümü ayrı imajda (`kullanici.img`, birincil IDE yardımcı disk), `make` yalnızca yoksa oluşturur, `make clean` silmez; testler temiz bir kopya kullanır.
- Kanıt: QEMU belgesi (`if=ide,index=1` = ide0 yardımcı); xv6 `ide.c` (disk seçimi bit 4, yokluk = durum 0).
- Sonuçlar ve riskler: `q35` makinesinde IDE yok (AHCI): orada iki bölüm de bağlanamaz, sistem dosyasız açılır.

### K14 — OS içinde programlama: kendi küçük dilimiz + yorumlayıcı (derleyici değil)
- Tarih / Durum: 2026-11-26 / **Yerine geçildi (K16)** — kullanıcı C istedi
- Soru: Kullanıcı OS çalışırken yazdığı programı nasıl çalıştıracak?
- Seçenekler: (A) C derleyicisi yazmak · (B) hazır derleyici taşımak (tcc, chibicc) · (C) küçük assembler · (D) kendi dilimiz + yorumlayıcı
- Karar: **D** — ~570 satırlık tek kullanıcı programı; sözcükleyici + özyinelemeli iniş, AST'siz doğrudan çalıştırma.
- Neden: A çok büyük; B "başkasının kodu yok" kuralına aykırı; C kullanımı zor ve öğretici değeri dar.
- Kaynak: R. Nystrom, "Crafting Interpreters".
- Sonuçlar ve riskler: yalnızca tam sayı ve en çok 127 baytlık metin; fonksiyon/dizi yok; program en çok 1024 sözcük.

### K15 — Dosya sistemi: FAT16 (kök dizin, 8.3 adlar)
- Tarih / Durum: 2026-11-26 / **Kabul** (kullanıcı "FAT16 ya da daha iyisi" dedi)
- Seçenekler: (A) kendi biçimimiz (K12) · (B) FAT16 · (C) ext2
- Karar: **B** — belgelenmiş standart; Linux okur/yazar (`mkfs.fat`, `mcopy`, `fsck.fat`); kendi ana makine aracımız
  gereksizleşti; küme zinciri parçalanma sorununu çözer. ext2 (i-node, blok grupları) kodu birkaç kat büyütürdü.
- Kanıt: çekirdeğin yazdığı disk `fsck.fat -n` ile temiz; Linux `mtype` ile OS'te yazılan dosyayı ve derlenen programı okuyor.
- Sonuçlar ve riskler: yalnızca kök dizin ve 8.3 ad (LFN yok, okunurken atlanır); tarih sabit (saat sürücüsü yok);
  FAT ve kök dizin bellekte tutulur.

### K16 — OS içinde programlama: kendi C derleyicimiz (C alt kümesi → x86-64)
- Tarih / Durum: 2026-11-26 / **Kabul** (kullanıcı "kendi dilimiz olmasın, C olsun" dedi)
- Seçenekler: (A) c4 tarzı tek geçişli sanal makine yorumlayıcısı · (B) chibicc tarzı AST + yerel kod üreten derleyici ·
  (C) hazır derleyici taşımak (tcc, chibicc)
- Karar: **B** — çıktı gerçek bir çalıştırılabilir dosya, çekirdek onu diğer programlar gibi halka 3'te yükler;
  libc de C ile yazılıp aynı derleyiciyle derlenir. C, "başkasının kodu yok" kuralına aykırı.
- Kaynak: chibicc README (aşamalar), c4 kaynağı (int 64 bit, sistem fonksiyonları yaklaşımı); kod alınmadı.
- Kanıt: `tests/cc_test.c` 37/37 (ana makinede); OS içinde editörle yazılan program derlenip çalıştı.
- Sonuçlar ve riskler: alt küme (struct, switch, unsigned, float yok); kendi çağrı düzenimiz (System V değil);
  kod üretimi optimize edilmez.

### K17 — OS'in dili İngilizce
- Tarih / Durum: 2026-11-26 / Kabul (kullanıcının isteği)
- Karar: kod, yorumlar, ekran mesajları, komutlar ve program adları İngilizce; proje belgeleri (`CLAUDE.md`,
  `Sistem_Yapısı.md`, `Os_docs`) Türkçe. Türkçe Q klavye düzeni ve UTF-8 desteği özellik olarak kaldı.

### K18 — İkinci hedef: Raspberry Pi 4 Model B; x86_64/QEMU referans platform olarak kalır
- Tarih / Durum: 2026-12-06 / **Kabul** (kullanıcının isteği)
- Soru: Pi'ye geçerken test edilebilir QEMU sürümü korunacak mı?
- Seçenekler: (A) yalnızca Pi, UART konsolu · (B) iki mimari tam eşitlikte · (C) tek ortak çekirdek, iki mimari;
  x86 referans, Pi kapsamı bilinçli olarak sınırlı ve adım adım genişler
- Karar: **C** — ortak kod zaten `arch.h` ve `boot_info` arkasında; x86 `make test` her değişiklikte ortak kodu sınar.
- Neden: x86 otomatik testi (tuş gönderme, ekran görüntüsü, fsck) en değerli güvence; gerçek donanımda hata ayıklama
  yavaş; Pi kodu da önce QEMU `raspi4b` ile sınanır (UART, GIC-400, mailbox/framebuffer, SDHCI taklit ediliyor,
  `info qtree` ile görüldü; PCIe/xHCI yok).
- Sonuçlar ve riskler: `arch/aarch64/` x86 katmanı kadar yeni kod; QEMU'nun taklit etmediği şeyler (PCIe, VL805,
  önbellek tutarlılığı, gerçek saat hızları) yalnızca donanımda doğrulanabilir.
- Yeniden değerlendirme: Pi gerçek donanımda ilk kez açıldığında.

### K19 — Pi açılışı: kapalı GPU firmware'i BIOS'un karşılığıdır; hazır bootloader yok
- Tarih / Durum: 2026-12-06 / **Kabul**
- Soru: Pi'de BIOS yok; çekirdeği kim yükleyecek?
- Seçenekler: (A) Pi firmware'i (`start4.elf`, `fixup4.dat`, `config.txt`) doğrudan `kernel8.img`'i yükler ·
  (B) U-Boot · (C) kendi ikinci aşama yükleyicimiz
- Karar: **A** — firmware kaçınılmaz (GPU önce o çalışır; donanımı o açar), x86'daki BIOS'un yerini tutar; U-Boot
  kural 1'e aykırı; C'de yüklenecek bir şey kalmıyor (firmware zaten FAT'ten dosya okuyor).
- Sonuçlar ve riskler: firmware dosyaları depoya girmez, derlemede `raspberrypi/firmware` deposundan `build/` altına
  indirilir. `boot_info`'yu çekirdeğin `arch/aarch64` kısmı mailbox'tan kendisi doldurur (x86'da Stage 2'nin işi).

### K20 — İki mimari için derleme: `ARCH` değişkeni, çapraz derleyici
- Tarih / Durum: 2026-12-06 / **Kabul**
- Karar: `make ARCH=x86_64|aarch64` (varsayılan x86_64), çıktılar `build/<arch>/`; mimariye özgü kurallar
  `arch/<arch>/arch.mk` içinde. aarch64 için Ubuntu'nun `aarch64-linux-gnu-gcc` + `ld` + `objcopy` (çapraz derleyici;
  kütüphane değil, kural 1'e uygun) ve GNU `as` (`.S`; NASM ARM'ı desteklemez). "Ayrı cross-compiler yok" kuralı
  tek mimari içindi, bununla yerine geçildi. `make test` her iki mimariyi de sınar.

### K21 — Pi kapsamı ve sırası
- Tarih / Durum: 2026-12-06 / **Kabul**
- Karar:
  - Klavye önce UART (seri terminalden UTF-8), **sonra mutlaka USB klavye** (PCIe → VL805 xHCI → USB → HID).
  - Disk: SD kart (EMMC2, SDHCI). Planda önce RAM diski vardı; QEMU `raspi4b` SDHCI'yi taklit ettiği için doğrudan
    SD sürücüsü yazıldı (geçici RAM disk kodu yazılıp atılmasın diye, kural 2).
  - `cc` için aarch64 arka ucu; ön uç (sözcükleyici, ayrıştırıcı) ortak.
  - Çok çekirdek (SMP) yok: Pi'nin 4 çekirdeğinden yalnızca 0 çalışır.
  - RAM: yalnızca firmware'in mailbox ile bildirdiği ilk bölge (~1 GiB altı); daha fazlası için DTB okumak gerekir.
  - UART zincirleme yükleyici: kendi protokolümüz ("BOOT" + boyut + imaj + toplam), bağımsız bir asm programı
    (`arch/aarch64/loader/loader.S`); çekirdek kimin yüklediğini bilmez.

### K22 — USB klavye: ortak kodda xHCI, kesme yerine yoklama, önce x86'da
- Tarih / Durum: 2026-12-06 / **Kabul**
- Soru: USB klavye nerede ve nasıl yazılsın? Pi'de USB, PCIe arkasındaki VL805 xHCI denetleyicisinde.
- Seçenekler: (A) yalnızca Pi için, donanımda deneyerek · (B) xHCI + USB + HID ortak kodda (`kernel/usb.c`), yalnızca
  PCI erişimi mimariye özel; önce x86 QEMU'da (`qemu-xhci` + `usb-kbd`) sınanır
- Karar: **B**. Olaylar her saat tikinde (100 Hz) yoklanır: MSI/IOAPIC ve Pi'de PCIe kesme yönlendirmesi gerekmez,
  gecikme en çok 10 ms. Yalnızca ilk klavye, hub yok, tuş tekrarı yok. Tuş konumu PS/2 "set 1" numarasına çevrilir,
  Türkçe Q tablosu (`kernel/keymap.c`) iki sürücüde ortak.
- Sonuçlar ve riskler: Pi tarafı eksik — BCM2711 PCIe denetleyicisinin kurulumu ve VL805 firmware'inin yüklenmesi
  (mailbox) yalnızca gerçek donanımda sınanabilir, ayrıntıları kaynaktan doğrulanmadan yazılmadı (kural 9);
  `arch/aarch64/pci.c` şimdilik "cihaz yok" döner. Pi'de DMA önbellek tutarlılığı (xHCI'nin yazdığı halkalar) da o
  zaman ele alınmalı: x86'da donanım tutarlı, Pi'de değil.

### K23 — Kelime işlemci: RTF dosyaları, `read_key` çağrısı
- Tarih / Durum: 2026-12-24 / **Kabul**
- Soru: `word` belgeleri hangi biçimde saklasın, tuşları nasıl alsın?
- Seçenekler: biçim (A) kendi ikili biçimimiz · (B) RTF · (C) .docx (ZIP + XML). Tuşlar (A) `key_event` + programda
  klavye düzeni · (B) düzeni çekirdekte bırakan yeni çağrı
- Karar: ikisinde de **B**. RTF düz metindir, küçük bir alt kümesi yeter ve başka programlar da açar; .docx sıkıştırma ve
  XML gerektirir. `read_key` ile Türkçe Q tablosu tek yerde kalır ve Pi'nin seri portu da klavye olarak çalışır.
- Sonuçlar ve riskler: bilinmeyen RTF komutları atlanır; Word'de yazılmış zengin bir belge burada kaydedilirse resim ve
  tabloları kaybolur. `read_key` kullanan program Ctrl+C ile durdurulamaz.

## 4. Aşama notu şablonu (`docs/asamalar/NN-ad.md`)
Her aşama sonunda Claude (kullanıcı onayladıktan sonra) **1-2 sayfalık** bir not yazar. Tez bölümünün iskeleti olarak tasarlandı. Dosya adı `docs/asamalar/05-gdt-idt.md` gibi. Dil: Türkçe, açık, süssüz.

```
# Aşama <n> — <ad>

## 1. Amaç
Tek paragraf: bu aşama neden var, işletim sisteminin hangi sorununu çözüyor?

## 2. Kavramlar
İlk kez geçen kavramlar (GDT, IDT, EOI...): her biri 2-3 cümle, bir de basit çizim/tablo.

## 3. Tasarım
Seçenekler ve neden bu seçildi (ilgili karar numarası: K<n>). Veri yapıları, bellek yerleşimi.

## 4. Gerçekleme
Hangi dosyalar, hangi fonksiyonlar (satır sayısı). Önemli kod parçası 5-15 satır (Türkçe yorumlu).

## 5. Doğrulama
Hangi test, hangi komut, **gerçek çıktı** (seri log / ekran görüntüsü adı / monitör çıktısı).

## 6. Sorunlar ve çözümleri
Karşılaşılan hata → kanıtla bulunan neden → çözüm (bu bölüm en değerlidir; tezin "öğrendiklerimiz" kısmı).

## 7. Sınırlar ve sonraki adım
Bilerek yapılmayanlar, bilinen eksikler, sıradaki aşamaya devredilenler.

## 8. Kaynaklar
Kullanılan sayfalar (`docs/03`'teki bağlantılar), lisans notları.
```
Kural: Not yalnızca **doğrulanmış** şeyleri "çalışıyor" diye yazar; denenmeyeni "denenmedi" olarak belirtir.

## 5. Tez bölümü eşlemesi (öneri)
| Tez bölümü | Dayandığı belgeler |
|---|---|
| Giriş: amaç, kapsam, "sıfırdan"ın sınırı | `CLAUDE.md`, `docs/09` K6, K7, `docs/06` §6 |
| İlgili çalışmalar: öğretim amaçlı ve hobi işletim sistemleri | `docs/07` (§1.1, §1.2), `docs/03` §2 |
| Açılış süreci: BIOS'tan long mode'a | `docs/02`, `docs/01`, `docs/09` K1-K3 |
| Çekirdek: kesmeler, bellek, görevler... | `docs/asamalar/NN-*.md` |
| Yöntem ve test | `docs/08`, `docs/05` |
| Değerlendirme: sınırlar, gerçek donanım, gelecek çalışma | `docs/02` §10, `docs/04` son bölüm, `docs/07` §3 |
| Kaynakça | `docs/03`, her aşama notunun §8'i |

**Not:** Kaynakçaya yazmadan önce bağlantıları **tekrar aç** (`docs/03` ⚠️ işaretli sayfalar dahil); bu belgelerdeki özetler 2026-11-26 okumasına dayanır ve bir akademik kaynakça yerine geçmez.
