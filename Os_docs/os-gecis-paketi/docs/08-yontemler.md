# 08 — Geliştirme yöntemleri

> **Bu belge sonra kullanılmak üzere eklenmiştir** (geçiş için gerekmez). `docs/07`'deki çıkarımları **bu projede uygulanabilir yöntemlere** çevirir.
> Etiketler: ✅ bu projede **denendi** · 📖 kaynakta okundu, bizde **denenmedi** · 💡 öneri (kullanıcı onayıyla benimsenir).

## 1. Aşama döngüsü ("laboratuvar modeli")

JOS ve 6.1810 gibi derslerin her laboratuvarı aynı biçimdedir: **başlangıç durumu → hedef → kendi çalışman → otomatik kontrol** (`docs/07` §1.1). Bu projede her aşama (Aşama 5, 6, ... ve G0–G5) şu döngüyle yürür:

| Adım | İçerik | Çıktı |
|---|---|---|
| 1. **Başlangıç durumu** | `make clean && make test` geçiyor mu? `git status` temiz mi? | "Başlangıç yeşil" notu |
| 2. **Hedef ve kapsam** | Tek cümlelik hedef; **yapılacaklar** ve **yapılmayacaklar** listesi (`docs/04`'te hazır) | Kullanıcı onayı |
| 3. **Tasarım notu** | Kısa karar kaydı: seçenekler, seçilen, neden (`docs/09`) | `docs/09` girdisi |
| 4. **Küçük adımlar** | Her adım derlenir ve `make test` geçer; adımlar commit'lenir | Commit'ler |
| 5. **Doğrulama kanıtı** | Seri log, ekran görüntüsü, monitör/GDB çıktısı (§3) | Kanıt dosyaları/alıntılar |
| 6. **Aşama notu** | Tez bölümü iskeleti (`docs/09` şablonu) | `docs/asamalar/NN-ad.md` |
| 7. **Dur ve özetle** | Öğrenci seviyesinde özet + onay | `Sistem_Yapısı.md` Durum kutusu |

Neden: Adım 1 "hangi değişiklik bozdu?" sorusunu cevaplar; Adım 2 kapsam kaymasını önler (`docs/06` §5); Adım 3 ve 6 tez metnini sonradan yazma yükünü ortadan kaldırır.

## 2. Test yöntemi

### 2.1 Mevcut katmanlar (✅ çalışıyor)
| Katman | Ne yakalar | Nerede |
|---|---|---|
| Derleme uyarıları (`-Wall -Wextra`) | Tip ve kullanım hataları | `Makefile` |
| `_Static_assert` | Bootloader ile kernel arasındaki yapı ofsetleri uyuşmazlığı | `kernel/main.c` |
| `selftest` (85 test) | `kprintf`, `string`, `utf8`, font mantığı | `kernel/selftest.c` |
| Açılış testi (`make test`) | Kernel açılıyor mu, seri logda beklenen satır var mı, ekran görüntüsü | `run.sh --test` |

### 2.2 Yeni mantığı nasıl test ederiz?
- **Saf mantık** (fiziksel sayfa ayırıcı, heap, bitmap, kuyruk, `kprintf` biçimleri): `selftest.c`'ye `check(...)` ile ekle (`docs/04` Aşama 7 ve 9 doğrulamaları böyle). Bu en ucuz ve en hızlı test.
- **Donanım davranışı** (kesme, zamanlayıcı, klavye): kernel içinden seri port satırı + beklenen satır (`run.sh --test` EXPECTED) ya da ekran görüntüsü.
- **Bilerek hata** (sıfıra bölme, sayfa hatası): beklenen `panic` satırının seri logda görüldüğünü kontrol et. 📖 Phil Opp'un yazısında panik beklenen test için ayrı çalıştırıcı kullanılır ve aynı çalıştırıcıda böyle **tek** test yapılabilir; bizim durumumuzda her bilerek-hata testi **ayrı derleme/çalıştırma** gerektirir (örn. `make test-panic CASE=div0`) 💡.

### 2.3 Başsız çalıştırma ve zaman aşımı
✅ `run.sh --test`: `-display none`, `-serial file:...`, `-monitor stdio` ile çalışır; beklenen satır görülünce ekran görüntüsü alınır; en çok `TIMEOUT` (varsayılan 60 sn) bekler. Takılan/yeniden başlayan sistemi zaman aşımı yakalar (Phil Opp da aynı nedenle zaman aşımı kullanır, 📖).

### 2.4 QEMU `isa-debug-exit` ile çıkış kodu (✅ denendi, henüz projede yok)
Amaç: başarı/başarısızlığı **60 sn beklemeden** ve log aramadan bildirmek.

Yöntem (Phil Opp'tan alınan fikir, bu projenin kernel'inde **denendi**):
```
qemu-system-x86_64 ... -device isa-debug-exit,iobase=0xf4,iosize=0x04
# kernel, selftest sonunda:   outb(0xf4, 0x10);     → QEMU çıkış kodu = (0x10 << 1) | 1 = 33
# kernel, panic'te:           outb(0xf4, 0x11);     → QEMU çıkış kodu = 35
```
Deneyin sonucu (2026-11-26, QEMU 8.2): çekirdek `outb(0xf4, 0x10)` yazınca QEMU **hemen** çıkış kodu **33** ile kapandı; seri logda `selftest: 85/85 basarili` ve `Kernel: Asama 4 tamamlandi` görüldü. (Cihaz eklenmeden bu porta yazmanın ne yaptığı **denenmedi**; cihaz yalnızca `--test` modunda eklenecekse normal çalıştırmada bu yazmanın zararsız olduğu önce doğrulanmalı. Çıkış koduna bağlı başarı/başarısızlık değerleri 0x10/0x11 Phil Opp'un seçimidir, zorunlu değil.)

Karar: **şimdilik eklenmedi** (sade kuralı). Mevcut `run.sh` yöntemi çalışıyor ve zaten başarısızlığı zaman aşımıyla yakalıyor. Eklenirse yapılacaklar: `arch.h`'e `arch_exit(int success)` arayüzü (x86_64'te port yazar), `run.sh --test`'te cihazı ekle ve `exit code 33 = BAŞARILI` kabul et; panik yolunda `35`. Kullanıcıyla konuş (`docs/09` K8).

### 2.5 Ana makinede birim test (💡 denenmedi, şimdilik önerilmez)
`kernel/lib/*.c` dosyalarını ana makine `gcc`'siyle derleyip çalıştırmak mümkün görünür, ama kernel kendi `memcpy/strlen` gibi sembolleri tanımladığı için ana makinenin libc'siyle **çakışabilir**; ayrıca `-nostdinc` düzeni ayrı bir derleme hattı ister. Sadelik kuralı nedeniyle `selftest` yeterli; ihtiyaç olursa ayrıca değerlendir.

### 2.6 CI (💡 denenmedi)
SerenityOS CI kullanıyor (✅ `docs/07` §1.2, ayrıntı okunmadı). Bizde bir GitHub Actions iş akışının `make test` çalıştırması mümkün olabilir ama QEMU/nasm kurulumu ve `console-setup-linux` fontu gerekir. **Önerilmez** (bağımlılık, bakım yükü); yerel `make test` yeterli.

## 3. Doğrulama kanıtı: hangi iddia için ne?

| İddia | Kanıt |
|---|---|
| "Açılıyor" | Seri log satırı + `screen.png` (açıp bak) |
| "Bellek haritası doğru" | `xp /…gx 0x9000` çıktısı + kernel'in yazdığı harita |
| "Kesme çalışıyor" | `ticks` değeri ve süre (örn. 1 sn ≈ 100 tik) |
| "Sayfa tabloları doğru" | QEMU monitörü `info mem` / `info tlb` (genel bilgi, **denenmedi**) + bilerek hata testi |
| "Bellek sızıntısı yok" | Ayır/bırak sonrası boş sayfa sayısı değişmedi |
| "Bootloader şu satıra kadar çalışıyor" | Seri kontrol noktası harfleri (`docs/05` §2.3) |
| "Satır sayısı arttı/azaldı" | `wc -l` ve `docs/06` §6 komutu |

**Kural:** kanıt yoksa iddia yok. Denenmeyen şey için "denenmedi" yaz.

## 4. Riskli katmanlar için ek özen
seL4'ün doğrulama sayfası, assembly, önyükleme kodu, makine arayüzü, donanım ve DMA'yı kanıtın dışında bırakıyor (✅ `docs/07` §1.3). Bizim için karşılığı:
- `boot/*.asm` ve `arch/x86_64/*.asm`: **en küçük** tutulur; her yordamın başında girdi/çıktı/bozulan yazmaç yorumu (`docs/06`).
- Her asm değişikliğinden sonra **hem `pc` hem `q35`** ile aç (`docs/01` G5 komutları) ✅.
- Değişiklik sonrası boot adımlarına kontrol noktası harfi eklemek (geçici; doğrulanınca sil).
- MMIO ve port erişimleri yalnızca `arch/x86_64/` içinde; adreslerin kaynağı yorumda.
- Gerçek donanım denenmedi (`docs/05` §5): bu belge hâlâ "QEMU'da çalışıyor" der, "çalışıyor" demez.

## 5. Dokümantasyon yöntemi
- **Kod ile birlikte yaz.** xv6, Oberon, Redox ve Osdev-Notes'un ortak yönü, kodun yanında bir **kitap/anlatı** olması (`docs/07` §2, desen 4). Bizde: her aşama bitince `docs/asamalar/NN-ad.md` (şablon `docs/09`).
- **Karar günlüğü** (`docs/09`): Pintos'un tasarım belgesi fikri (`docs/07` §1.1). Neden o seçildi, hangi alternatifler vardı?
- **Tek doğruluk kaynağı:** bellek yerleşimi, `boot_info`, aşama durumu **bir yerde** durur (`docs/02`, `Sistem_Yapısı.md`); başka yerlerde tekrar etme, işaret et.
- **Kaynak atfı:** her dış fikir için bir satır (`docs/03` §4).
- **Eskiyen yorum/doküman hatadır:** aşama sonu kontrol listesi bunu denetler (`docs/06` §7).

## 6. Kodlama stili: SerenityOS'tan alınabilecek küçük öneriler (💡)
`docs/06` zaten geçerli. SerenityOS stil belgesinden (✅ okundu) **kullanıcıyla onaylanırsa** eklenebilecekler:
- İsimlerde tam sözcük; kısaltma yalnızca daha standartsa (örn. `irq`, `gdt` kabul).
- Çağrı noktasında anlamsız `bool` argüman (`f(x, true, false)`) yerine adlandırılmış sabit veya `enum`.
- `#define` yerine `const`/`static inline` (zaten `docs/06`'da); başlık korumaları mevcut düzende (`#ifndef …_H`) kalsın.
- `FIXME:` yorumu kişi adı olmadan; aşama sonunda bu etiketli satırlar raporlanır (`grep -rn FIXME`).
- Otomatik biçimlendirme (`clang-format`): faydalı olabilir ama yeni bir araç ve yapılandırma dosyası ekler; **onay gerekir**, varsayılan olarak eklenmez.

## 7. Sürüm kontrol yöntemi
(OSDev: sürüm kontrolsüz çalışmak ve dış takvim taahhüdü kaçınılacak şeyler, ✅ `docs/07` §1.4.)
- Her aşama ayrı dal veya en az ayrı commit; commit mesajı `AşamaKodu: ne yapıldı` (örn. `A5: IDT ve istisna işleyicileri`).
- Geri dönüş etiketleri: `uefi-son`, `bios-ilk`, `asama-5` ...
- Birleştirme (merge) ve itme (push) kullanıcıya sorulur. Kullanıcı istemeden commit atma; kullanıcı onayladığında aşama sonunda öner.
- `build/` git'te yok; `referans/` geçiş bitince kullanıcıyla konuşup silinir.

## 8. Mimari seçim rehberi (yeni büyük karar gerektiğinde)
1. Karar sorusunu tek cümleyle yaz ("Çekirdek 0x100000'da birebir eşlemeli mi kalsın?").
2. En az iki seçenek; her biri için **1 sayfalık** kaynak (OSDev, Osdev-Notes, SDM) oku; `docs/03`'e bağlantı ekle.
3. Kriterler: **anlaşılırlık** (öğrenci anlatabilir mi), **kod bütçesi** (satır sayısı), **doğrulanabilirlik** (QEMU'da nasıl kanıtlarız), **geri dönüş maliyeti**.
4. Tablo çıkar; öneri + gerekçe; **kullanıcıya sor**.
5. Karar günlüğüne yaz (`docs/09`); eski kararlar silinmez, "yerine geçildi" olarak işaretlenir.

## 9. Zaman ve kapsam yönetimi
- Her aşamada **en küçük çalışan sürüm** önce (Linux'un "öğrenmek için küçük başla" yaklaşımının sade yorumu, `docs/07` §1.1).
- Kapsam kesme sırası (süre kısıtlıysa): 5-9 + 10 çalışan çekirdek; 11-12 ileri çalışma; 13 isteğe bağlı (`docs/04` son bölüm).
- Çelişen hedefleri aynı aşamaya sıkıştırma (OSDev'in kaçınılacaklar listesi): örn. "çok çekirdek + kullanıcı modu + dosya sistemi" tek aşama olamaz.
- Kullanıcıya her aşama sonunda **kalan işin** ve **kesilebilecek işlerin** durumu söylenir.
