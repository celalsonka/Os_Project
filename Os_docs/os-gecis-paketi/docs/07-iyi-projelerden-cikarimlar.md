# 07 — İyi işletim sistemi projelerinden çıkarımlar

> **Bu belge sonra kullanılmak üzere eklenmiştir.** UEFI→BIOS geçişi için gerekmez. Yeni bir mimari karar verirken, bir aşamaya başlarken veya tez metnini yazarken bakılır (`CLAUDE.md` doküman haritası).

## 0. Nasıl okunur
Her satır üç parçadır: **Gözlem** (kaynakta ne yazıyor) → **Bizim için çıkarım** → **Nerede kullanılır**.
Etiketler:
- ✅ **okundu** — sayfa 2026-11-26'da açılıp okundu; gözlem o sayfaya dayanır.
- 💭 **yorum** — gözlemden çıkardığımız sonuç; kaynağın kendi iddiası değil, bizim yorumumuz.
- ⚠️ **sınır** — sayfada bulunmayan/doğrulanamayan bilgi. Bu bilgiyi "kaynakta yazıyor" diye aktarma.

> **Dürüstlük notu:** Burada projelerin **README/ders/belge sayfaları** okundu; kaynak kodları ve tarihçeleri incelenmedi. "X projesi şunu iyi yapıyor" cümleleri bu sayfalardaki tanıma dayanır, kodun kalitesine dair bir hüküm değildir. Bir projeden bir yöntemi alırken önce ilgili depoyu/belgeyi gerçekten aç.

---

## 1. Proje proje

### 1.1 Öğretim amaçlı küçük sistemler (bizim hedefimize en yakın olanlar)

**xv6 ve MIT 6.1810 / JOS (6.828)**
- ✅ xv6, Unix v6'nın küçük bir yeniden yazımıdır. x86 sürümü artık bakım görmüyor; ekip RISC-V sürümüne geçti (`xv6-public` ve `xv6-riscv` README'leri). Kitabın RISC-V sürümü bölümleri: işletim sistemi arayüzleri, organizasyon, sayfa tabloları, tuzaklar ve sistem çağrıları, kesmeler ve sürücüler, kilitleme, zamanlama, dosya sistemi, eşzamanlılık.
- ✅ 6.1810 laboratuvar sırası: yardımcı programlar → sistem çağrıları → sayfa tabloları → tuzaklar → copy-on-write → kilitler → ağ sürücüsü → dosya sistemi → mmap.
- ✅ JOS (6.828, 2018) laboratuvarları: açılış → bellek yönetimi → kullanıcı ortamları → kesintili çoklu görev → dosya sistemi/spawn/kabuk → ağ sürücüsü (veya bitirme projesi). Dersin hedefi, işletim sistemini "baştan inşa ederek" derin kavrayış kazandırmak; öğrenciye iskelet kod verilir, zor işi kendisi yapar.
- 💭 **Çıkarım:** Bizim sıramız (`docs/04`: açılış → kesmeler → bellek → görevler → kullanıcı modu → dosya sistemi) bu iki dersin sırasıyla örtüşüyor; bu, sıranın keyfi olmadığını gösterir. Her aşamayı bir "laboratuvar" gibi tanımla: **başlangıç durumu, hedef, doğrulama** (`docs/08` §1).
- 💭 Kullanım: Aşama planlarken; tezde "aşama sırasını nasıl seçtik" bölümünde atıf.
- ⚠️ 6.1810 sayfası notlandırma/test düzenini yazmıyor; JOS sayfası `make grade` benzeri otomatik notlandırmayı anmıyor. Bu ayrıntıları kaynak gibi aktarma.

**Pintos (Stanford CS140)**
- ✅ Dört proje: iş parçacıkları (alarm saati, öncelikli zamanlama), kullanıcı programları (argüman geçirme, sistem çağrıları), sanal bellek (sayfalama, yığın büyümesi, bellek eşlemeli dosyalar), dosya sistemleri. Notlandırma bölümü "Testing" ve "Design" olarak ikiye ayrılıyor; tasarım da *Design Document* ve *Source Code* olarak. Ekte örnek bir tasarım belgesi var (içindekiler sayfasından; içerik açılmadı).
- 💭 **Çıkarım:** Kodun yanında **yazılı tasarım** ayrı bir ürün olarak değerlendiriliyor. Bitirme projesinde de kod kadar *neden böyle yaptık* belgesi puan getirir → `docs/09` (karar günlüğü ve aşama notu).
- ⚠️ Sayfa yalnızca içindekiler; QEMU kullanımı veya `make check` bilgisi bu sayfadan doğrulanamadı (yalnızca Bochs anılıyor).

**Project Oberon (Wirth ve Gutknecht)**
- ✅ Bir işletim sistemini, derleyiciyi ve bilgisayarı baştan tasarlayan bütün bir sistem; kitapla tam olarak belgelenmiş (2. baskı 2013). Sitenin ifadesine göre sade ve açık olması **tek bir kişinin bütün sistemi bilip gerçekleştirebilmesine** izin veriyor.
- ✅ Bağımsız bir incelemeye göre çekirdek, dosya sistemi, pencere sistemi, sürücüler, editör, derleyici ve ağ yığını toplam 12.277 satır Oberon kodu (derleyici ≈4000 satır) (ikincil kaynak: bir blog incelemesi; resmî sayı değil).
- 💭 **Çıkarım:** "Sade" hedefinin en güçlü örneği: sistemin tamamını bir kitapta anlatabilecek kadar küçük tutmak. Bizim için ölçüt: *bir öğrenci kernel'in tamamını bir günde okuyup jüriye anlatabilmeli.* Şu an kernel+arch ≈1590 satır; bütçeyi bilinçli büyüt (`docs/06`).
- 💭 Kod ve kitabı **birlikte** üretmek (belge sonradan değil, aşamayla birlikte yazılır) → `docs/09`.

**Linux 0.01 / ilk duyurular (Linus Torvalds, 1991)**
- ✅ İlk iletilerde proje büyük ve profesyonel bir iş değil, hobi olarak anılıyor; amaç 386'nın özelliklerini (özellikle görev değiştirmeyi) öğrenmek, Minix benzeri basit bir sistemden başlamak, sonunda GCC'yi onun üzerinde derleyebilmek. 0.01 yalnızca kaynak koduydu ve **çalışmıyordu**; yazar bunu sembolik bir adım olarak tanımlıyor.
- 💭 **Çıkarım:** (a) Büyük sistemler "çalışan her şey" hedefiyle değil, **bir donanım özelliğini öğrenme** hedefiyle başlayabilir; (b) bir aşamanın "çalışmayan ama kavramı gösteren" ilk sürümü olabilir, ama bizim kuralımız (`CLAUDE.md` kural 6) **doğrulanmadan bitti denmemesi**; yani bu bir ilham, kural esnetme izni değildir. (c) Geri bildirim toplama: jüriye/danışmana erken göster.
- ⚠️ Sürüm 0.01'in boyutu kaynakta verilmiyor.

### 1.2 Sıfırdan yazılmış büyük/ciddi hobi sistemleri

**SerenityOS**
- ✅ Sıfırdan yazılan, çekirdeği de kendi olan, x86-64, Arm ve RISC-V için grafik arayüzlü Unix benzeri sistem; BSD-2 lisanslı. Derleme ana makineden çapraz derlemeyle yapılır ve varsayılan komutlar QEMU'da açar. README'de CI ve fuzzing rozetleri var.
- ✅ Kodlama stili belgesi: tam sözcükle isimlendirme (kısaltma yalnızca daha standartsa), `const`/`inline` kullanımı `#define`'a tercih, **yorumlar tam cümle ve "neden"i anlatır** ("ne yapıyor"u değil; gerekirse ad değiştir), `FIXME` yorumlarında kişi adı yok, çağrı noktasında `bool` yerine `enum` tercih, biçimlendirme `.clang-format` ile otomatik.
- 💭 **Çıkarım:** (a) Kodlama stilini **yazılı ve tek yerde** tutmak (bizde `docs/06`); (b) otomatik biçimlendirme aracı projeyi tutarlı tutar (`clang-format` eklemek **isteğe bağlı** küçük bir adım, bağımlılık değil geliştirme aracı olduğu için sade kuralımızı bozmaz ama kullanıcıya sorulur); (c) `bool` bayrak argümanı yerine adlandırılmış sabit/enum → okunabilirlik.
- ⚠️ Sayfa dizin adlarını (Kernel, Userland, Tests, Toolchain...) listeliyor ama içeriklerini veya test düzenini anlatmıyor; testlerin nasıl yazıldığını bu kaynaktan aktarma.

**ToaruOS**
- ✅ Çekirdek (Misaka), C kitaplığı ve dinamik bağlayıcı, **önyükleyiciler (BIOS ve EFI, `boot/` dizininde)**, kompozitör, terminal ve araçlar proje içinde yazılmış; çalışma zamanı üçüncü taraf bağımlılığı yok. Depo yapısı: `kernel`, `libc`, `lib`, `apps`, `boot`, `modules`, `base`, `util`, `tests`. Kişisel bir proje olduğu açıkça yazılı. README, "sıfırdan"ın çekirdek sistem için geçerli olduğunu, araç zincirinin (binutils/GCC) ayrı hazırlandığını belirtir.
- 💭 **Çıkarım:** (a) Kendi önyükleyici + kendi libc ile **bağımsız bir küçük dünya** kurulabilir; bizim `boot/` + `kernel/lib/` düzenimiz aynı yaklaşım. (b) **Kapsamı dürüst yazmak:** "sıfırdan" derken neyin dışarıdan geldiğini (derleyici, bağlayıcı, QEMU, font dosyası Terminus) açıkça yaz; jüri sorusuna hazır olursun → `docs/09` K-kararları. (c) Test dizini kök seviyede ayrı (`tests/`); bizde testler `selftest.c` + `run.sh --test`.
- ⚠️ ToaruOS'un test düzeni ve yükleyici kodu incelenmedi.

**Redox OS**
- ✅ Rust ile yazılmış, mikro çekirdekli, tam bir işletim sistemi hedefi; güvenlik ve güvenilirlik vurgusu; seL4, MINIX, Plan 9, Linux ve BSD'den esinlendiğini söylüyor. Bileşenler (çekirdek, sürücüler/temel sistem, dosya sistemi, libc, kabuk) **ayrı depolarda**; ana depo bunları bağlayan derleme sistemi. Redox Kitabı tasarımı, işleyişi, katkı ve dağıtımı anlatıyor.
- 💭 **Çıkarım:** Bileşenleri ayırmak büyük projede işe yarar; bizim ölçeğimizde **tek depo, tek derleme** daha sadedir. Fikir olarak "kitap" biçiminde belge (tasarım + nasıl çalışır) bizim `docs/` için iyi bir model.
- ⚠️ Sayfalar QEMU/test sürecini anlatmıyor; Redox'un neden mikro çekirdek seçtiği alıntılanan bölümde açıklanmıyor.

### 1.3 Tasarım felsefesi örnekleri (kapsam dışı ama bilmek gerekir)

**MINIX 3 ve seL4 (mikro çekirdekler)**
- ✅ MINIX 3 sitesi: güvenilirlik, esneklik ve güvenlik hedefleniyor; çekirdek "çok küçük" ve çekirdek modunda çalışıyor, geri kalan her şey kullanıcı modunda, birbirinden yalıtılmış süreçler (çekirdek boyutu verilmiyor).
- ✅ seL4: "yüksek güvence, yüksek başarım" mikro çekirdeği; makine ile kanıtlanmış doğrulama. Doğrulama sayfasına göre kanıtlar yüksek seviyeli belirtimden ikili koda uzanıyor ve bilgi sızıntısı olmaması gibi özellikleri kapsıyor; ama **assembly, önyükleme kodu, makine arayüzü, donanım ve DMA** doğrulama varsayımlarının dışında.
- 💭 **Çıkarım (önemli):** Çok titiz bir proje bile **önyükleme ve assembly katmanını** kanıtın dışında bırakıyor; çünkü orası donanıma en yakın ve en zor doğrulanan yer. Bizim bootloader'ımız (özellikle gerçek donanımda) en az test edilen parçadır → onu **küçük tutmak**, **kontrol noktaları** (`docs/05` §2.3) ve **gerçek donanım denenmedi** uyarısı. Mikro çekirdek mimarisi bu projenin kapsamında **değildir** (`docs/09` K7); tezde "neden monolitik/basit" sorusunun cevabı olarak bilinmeli.
- ⚠️ seL4 sayfasında çekirdek boyutu, yetenek (capability) tasarımı gibi ayrıntılar yok; bunları bu kaynaktan aktarma. MINIX sayfası öğretimde kullanıldığını söylemiyor.

### 1.4 Rehberler ve topluluk bilgisi

**OSDev wiki: Getting Started / Required Knowledge**
- ✅ Önerilen sıra: amaçları belirle; tasarım özetini yaz ve **sürüm kontrolünde tut**; geliştirme ortamını kur; asgari bir sistemi öğretici izleyerek aç; sonra yönünü seç; emülatörde **ve** gerçek donanımda dene. Kaçınılacaklar: sürüm kontrolsüz çalışmak, **dış takvim taahhüdü**, çelişen hedefleri aynı projeye sıkıştırmak, "hazırlık" adı altında erteleme.
- ✅ Gerekli bilgi: onaltılık/ikilik, veri yapıları, C, assembly, araç zinciri (derleyici, bağlayıcı, make), emülatörler, yürütülebilir dosya biçimleri, hedef işlemcinin kılavuzları, **mevcut işletim sistemlerini incelemek**.
- 💭 **Çıkarım:** Bu projedeki şu uygulamalar zaten bu öğütlerle uyumlu: tasarım belgesi sürüm kontrolünde (`Sistem_Yapısı.md`), QEMU ile test. Eksik olan: **gerçek donanım denemesi** (kullanıcı yapar, `docs/05` §5) ve **tasarım özetinin güncel tutulması** (aşama sonu kontrol listesi, `docs/06` §7).

**Osdev-Notes (kitap biçimli notlar)**
- ✅ Bölüm sırası: derleme ve önyükleme protokolleri → mimari ve temel sürücüler (GDT, kesmeler, ACPI, APIC, zamanlayıcı, PS/2) → video çıkışı → bellek yönetimi (fiziksel, sayfalama, sanal bellek yöneticisi, heap) → zamanlama → kullanıcı alanı ve sistem çağrıları → süreçler arası iletişim → dosya sistemi → ELF yükleme → ileri konular; ekler: sorun giderme, ipuçları, NASM, hata ayıklama, bellek koruması. Lisans CC BY-NC 4.0.
- 💭 **Çıkarım:** Bu sıra `docs/04` ile örtüşüyor; ayrıca **"Sorun giderme" ve "Hata ayıklama" eklerini** yazmak kitabın bir parçası → bizim `docs/05` da aynı rolde.

**Phil Opp: "Writing an OS in Rust" — Testing yazısı**
- ✅ Çekirdek testleri QEMU içinde çalışır: `isa-debug-exit` aygıtı (`iobase=0xf4`, `iosize=0x04`) sayesinde çekirdek bir porta yazarak QEMU'dan **çıkış kodu** verir (kod = (değer<<1)|1); seri port çıktısı ana makinenin konsoluna yönlendirilir; `-display none` ile başsız çalışır; takılma/yeniden başlatma döngülerine karşı **zaman aşımı**; testler hem modül içi birim testi hem ayrı **entegrasyon** testleri olarak ayrılıyor; panik beklenen test için panik işleyicisi başarı koduyla çıkıyor (aynı çalıştırıcıda bu türden **tek** test olabiliyor).
- 💭 **Çıkarım:** Bizim `run.sh --test` bu yöntemin sade bir benzeri (seri log + zaman aşımı + başsız). **Çıkış kodu ile başarı/başarısızlık bildirimi** eklemek hızlı hata yakalama sağlar. Bu yöntemin QEMU kısmını bu projenin kernel'iyle **denedik**: bkz. `docs/08` §2.4.

---

## 2. Ortak desenler (özet çıkarımlar)

| # | Desen | Kimde görülüyor | Bizde karşılığı |
|---|---|---|---|
| 1 | **Küçük ve anlaşılır tut**; bütün sistemi bir kişi bilebilmeli | Oberon, xv6 | `docs/06` sadelik kuralları |
| 2 | **Sıralı aşamalar**, her biri bir öncekinin üstüne | xv6/6.1810, JOS, Pintos, Osdev-Notes | `docs/04` Aşama 5-13 |
| 3 | Her aşamada **başlangıç → hedef → doğrulama** | JOS, 6.1810 laboratuvarları | `docs/08` §1 aşama döngüsü |
| 4 | **Kod + yazılı açıklama** birlikte | xv6 kitabı, Oberon kitabı, Redox kitabı, Osdev-Notes | `docs/09` aşama notu |
| 5 | **Tasarım belgesi** ayrı bir ürün | Pintos | `docs/09` karar günlüğü |
| 6 | **Otomatik, başsız test** (QEMU + seri port + zaman aşımı) | Phil Opp, SerenityOS (CI) | `run.sh --test`, `selftest` |
| 7 | Riskli katman (**boot/assembly**) küçük ve ayrı tutulur | seL4'ün varsayım listesi | `boot/` ayrı, kontrol noktaları |
| 8 | **Yazılı kodlama stili**; yorum "neden"i anlatır | SerenityOS | `docs/06` + `CLAUDE.md` kural 4 |
| 9 | **Kapsamı dürüst yaz** ("sıfırdan" neyi kapsıyor) | ToaruOS README | `docs/09` K-kararları, `docs/03` sınırlar |
| 10 | **Sürüm kontrol**, dış takvimden kaçınma, çelişen hedef yok | OSDev Getting Started | git etiketleri/dallar, `CLAUDE.md` kural 3 |
| 11 | Küçük, **öğrenme odaklı** başlangıç; ilk sürüm kusurlu olabilir | Linux 0.01 | Aşama başına en küçük çalışan sürüm |
| 12 | Mimari felsefe **bilinçli seçilir** (monolitik / mikro çekirdek) | MINIX 3, seL4, Redox | `docs/09` K7 |

## 3. Bu projede bilerek yapmayacaklarımız
- **Mikro çekirdek / kullanıcı alanı sürücüleri** (MINIX 3, seL4, Redox): tek adres alanlı basit çekirdek yeterli; mikro çekirdek bitirme projesini aşar.
- **Biçimsel doğrulama** (seL4): maliyeti projeyi aşar; yerine doğrulama kanıtları (log, ekran, dump).
- **Rust'a geçiş** (Redox, Phil Opp): proje C + NASM; dil değiştirmek geçişin amacı değil.
- **Fuzzing, büyük CI altyapısı** (SerenityOS): yerel `make test` yeterli; GitHub Actions ile `make test` çalıştırmak ileride isteğe bağlı küçük bir adımdır (denenmedi).
- **GUI, POSIX uyumluluğu, paket yöneticisi, port'lar** (SerenityOS, Redox, ToaruOS): kapsam dışı.
- **Çok depolu yapı** (Redox): tek depo.

## 4. Bu belgenin sınırları
- Kaynakların yalnızca tanıtım/belge sayfaları okundu; **kod incelemesi yapılmadı**.
- Okunamayan veya ayrıntı vermeyen sayfalar ⚠️ ile işaretli; boşlukları tahminle doldurma.
- Bir yöntemi koda uygulamadan önce kaynağı yeniden aç ve **kendi sistemimizde dene**; denenmeyen yöntemi "çalışıyor" diye yazma.
- Güncellik: 2026-11-26 okuması.
