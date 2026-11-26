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
- Durum: Kabul (kullanıcının mevcut kararı)
- Karar: Pi modeli ve açılış yöntemi belirlenene kadar Pi'ye özgü kod yazılmaz. `boot_info` firmware'den bağımsız tutulur; ileride sürüm 3'te `dtb` eklenir.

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
