# 04 — Geliştirme yol haritası (geçişten sonra)

UEFI→BIOS geçişi bittikten sonra yeni özellikler bu sırayla eklenir. **Her aşama küçük, bağımsız doğrulanabilir ve kullanıcı onayıyla ilerler.**
Aşama numaraları `Sistem_Yapısı.md` ile aynıdır (Aşama 0-4 yapıldı). Hazır bir aşamayı yeniden numaralandırma.

> Güven etiketleri: ✅ OSDev/belge okundu (`docs/03`), 📚 genel bilgi + Intel SDM'den **doğrulanacak**, ⚠️ bu oturumda doğrulanmadı. Bir ⚠️/📚 satırını koda dökmeden önce kaynağı oku ve QEMU'da dene.

## 0. Her yeni özellik için çalışma şablonu

1. **Oku:** bu belgedeki ilgili aşama + `docs/03`'teki kaynaklar + `docs/06` (sadelik).
2. **Kapsamı yaz:** "Bu aşamada YAPILMAYACAKLAR" listesini kullanıcıyla onayla (kapsam kayması en büyük risk).
3. **Önce arayüz, sonra kod:** yeni modülün başlığını (`kernel/include/x.h`) 5-15 satırla yaz, kullanıcıya göster. Önemli bir seçim varsa karar günlüğüne ekle (`docs/09`); aşama döngüsü için `docs/08` §1.
4. **Küçük adım:** her adım sonunda derlenir ve `make test` geçer. Bozuksa devam etme.
5. **Test ekle:** mimariden bağımsız mantık (ayırıcı, string, bellek) `kernel/selftest.c` içine test olarak girer; donanım (kesme, zamanlayıcı) için seri log + ekran görüntüsü.
6. **Mimari ayrımı:** port I/O, özel register, `asm` yalnızca `arch/x86_64/`'te; ortak kod `kernel/include/arch.h` arayüzünden kullanır. Yeni arayüz fonksiyonu gerekirse `arch.h`'e ekle.
7. **Dur:** özet (öğrenci seviyesinde), doğrulama çıktısı, değişen dosyalar → onay → `Sistem_Yapısı.md` Durum kutusunu işaretle → kullanıcı isterse aşama notu (`docs/09` §4, `docs/asamalar/`).

Kernel derleme bayrakları (mevcut `arch/x86_64/config.mk`): `-mno-red-zone -mgeneral-regs-only -fcf-protection=none`. Bunlar kesme koduna doğrudan etkiler: red zone kapalı olduğu için kesme yığındaki veriyi bozmaz, SSE kapalı olduğu için kesme girişinde FPU/SSE durumu kaydetmek gerekmez. **Bu bayrakları kaldırma.**

---

## Aşama 5 — GDT, IDT, istisnalar

**Amaç:** Kernel kendi GDT/IDT'sini kurar; CPU hatası olduğunda (sıfıra bölme, geçersiz bellek, #GP) sessiz triple fault yerine **neyin nerede bozulduğunu** ekrana/seriye yazar.

**Önemli:** Bootloader'ın GDT'si Stage 2 belleğinde (`0x7E00` civarı) ve **geçici**. Kernel kendi GDT'sini kurmadan o belleği başka amaçla kullanma ve kesme açma.

**Kavramlar:** GDT (long mode'da yalnızca kod/veri seçicileri anlamlı), IDT (256 vektör × 16 bayt), kesme kapısı ile tuzak kapısı farkı, hata kodu, `iretq`, CR2.
**Yapılacaklar**
- `arch/x86_64/gdt.c`: boş, kernel kod (L=1), kernel veri; `lgdt`; **CS'yi `lretq` ile yeniden yükle**, veri segmentlerini yükle.
- `arch/x86_64/idt.c` + asm saplamaları: 32 istisna için küçük saplamalar (vektör numarasını ve — hata kodu olmayanlarda — sahte 0 hata kodunu yığına koyup ortak koda atlar). Ortak asm kodu yazmaçları kaydeder, C'deki `exception_handler(struct regs *)`'i çağırır.
- Hata kodu iten istisnalar: **8, 10, 11, 12, 13, 14, 17** (ve nadiren 21, 29, 30 — SDM Cilt 3A Böl. 6'dan doğrula 📚).
- `exception_handler`: vektör adı, RIP, hata kodu, #PF'de **CR2**, yazmaç dökümü → `panic`.
- Önce yalnızca istisnalar; **`sti` yok** (donanım kesmesi Aşama 6).
- (İsteğe bağlı 5b) TSS + IST: double fault'u ayrı yığında yakalamak için. Aşama 12'de (ring 3) zaten gerekecek; erken eklemek daha çok şey öğretir ama aşamayı büyütür → kullanıcıya sor.

**Doğrulama:** `selftest`'e dokunmadan, geçici deneme kodu: `int3` (#BP, vektör 3), `1/0` (#DE), `*(volatile int*)0x100000000ULL` (#PF).
**Tuzak:** `NULL` (adres 0) okumak **#PF vermez**: bootloader ilk 4 GiB'ı birebir eşliyor. #PF denemesi için 4 GiB üstü bir adres kullan; adres 0'ı eşlemeden çıkarmak Aşama 8'in işidir.
**Tuzak:** Boş IDT girdisi → #GP → girdi yok → #DF → girdi yok → **triple fault** (`docs/05`). Önce tüm 32 vektörü doldur.
**Tuzak:** Kapıdaki seçici **64-bit kod** tanımlayıcısı olmalı (✅ OSDev IDT).
**Kaynaklar:** ✅ OSDev *Interrupt Descriptor Table*; Intel SDM 3A Böl. 6; phil-opp "CPU Exceptions" ve "Double Faults" (kavram, Rust).
**YAPMA:** karmaşık bir kesme çerçevesi, kayıt tabanlı işleyici tablosu (Aşama 6'ya kadar), `syscall` (Aşama 12).

## Aşama 6 — PIC ve zamanlayıcı (PIT)

**Amaç:** İlk donanım kesmesi: saniyede ~100 tik, `ticks` sayacı, `sleep_ms()`.
**Kavramlar:** 8259 PIC, IRQ→vektör eşleme (yeniden eşleme gerekçesi), EOI, maske, PIT bölen, `sti`/`cli`.
**Yapılacaklar** (✅ OSDev *8259 PIC* ve *PIT*)
- PIC'i yeniden eşle: usta 0x20, köle 0x28 (varsayılan 0x08–0x0F istisnalarla çakışır). Başlatma ICW1–ICW4; portlar 0x20/0xA0 komut, 0x21/0xA1 veri. Tüm IRQ'ları maskele, yalnızca IRQ0'ı aç.
- PIT kanal 0: komut portu 0x43'e `0x34`, sonra bölen düşük+yüksek bayt 0x40'a; bölen = 1193182 / hedef Hz. Örnek 100 Hz → ≈11932.
- IRQ0 işleyicisi: `ticks++`, **EOI** (`out 0x20, 0x20`). Köle IRQ'lar için (8–15) hem köleye hem ustaya EOI.
- Sahte IRQ 7/15: ISR'ye bak, ayarlı değilse EOI **gönderme** (IRQ15'te ustaya yine gönder).
- `sti` yalnızca her şey hazır olunca.
**Doğrulama:** Açılıştan 1 sn sonra `ticks ≈ 100` seri logda; `sleep_ms(500)` gerçekten ~0.5 sn.
**Tuzak:** EOI unutmak → o IRQ bir daha gelmez (sistem "donar"). İşleyicide `kprintf` kullanmak seri portu yavaşlatır ve yeniden-giriş sorunu yaratır; tik işleyicisi yalnızca sayaç artırsın.
**YAPMA:** APIC/IOAPIC/HPET (PIC yeterli; APIC ileride, SMP gerekirse), tickless, dinamik frekans.

## Aşama 7 — Fiziksel bellek yöneticisi (PMM)

**Amaç:** `pmm_alloc_page()` / `pmm_free_page()`; açılışta bellek haritasından kaç sayfa boş olduğunu bilmek.
**Kavramlar:** sayfa (4 KiB), E820 haritasını **temizleme**, ayırıcı türleri (✅ OSDev *Page Frame Allocation*: bitmap, serbest liste, buddy).
**Tasarım (öneri: bitmap):** tüm sayfalar önce "kullanımda"; sonra E820'de `MEM_USABLE` olan aralıklar sayfa sınırına **içe doğru** yuvarlanıp (taban yukarı, son aşağı) boşaltılır; sonra şunlar tekrar "kullanımda" yapılır: **alt 1 MiB'ın tamamı** (boot_info, sayfa tabloları, BIOS alanları), **kernel imajı** (`_start` … `__bss_end`), bitmap'in kendisi, `boot_info` içindeki framebuffer. "Ayrılmış" bölge her çakışmada kazanır. Bitmap'i kernel'in hemen arkasına koy (birebir eşleme olduğundan doğrudan erişilebilir).
**Bilinen kısıtlar**
- Bootloader yalnızca **ilk 4 GiB**'ı eşliyor → 4 GiB üstü RAM Aşama 8'e kadar **yok sayılır** (256 MiB QEMU'da sorun yok).
- E820 girdileri sırasız/çakışık/sıfır uzunluklu olabilir (✅ OSDev); ACPI ek öznitelik bit 0 temizse girdiyi yok say (✅).
**Doğrulama:** (1) `selftest`: 100 sayfa ayır, hepsi farklı ve hizalı, serbest bırak, sayaç aynı. (2) Açılışta özet: `Boş bellek: 254 MiB (65xxx sayfa)`. (3) Aynı sayfa iki kez verilmiyor.
**YAPMA:** buddy allocator, NUMA, büyük sayfa (2 MiB) desteği, sayfa başına meta veri dizisi, `kmalloc` (Aşama 9).

## Aşama 8 — Sanal bellek (kendi sayfa tabloları)

**Amaç:** Bootloader'ın geçici tablolarını bırakıp kernel kendi PML4'ünü kurar; yetkiler (kod salt-okunur, veri NX, adres 0 eşlemesiz) ve `map_page()/unmap_page()`.
**Önce karar (kullanıcıyla):** kernel **0x100000'da birebir eşlemeli kalsın mı** (şimdiki durum, sade) yoksa **üst yarıya** mı taşınsın (0xFFFFFFFF80000000 civarı; kullanıcı programları Aşama 12'de alt yarıyı kullanır)? Üst yarı daha "gerçek" bir tasarımdır ama linker script, erken sayfa tabloları ve bootloader'da değişiklik ister (✅ OSDev *Higher Half x86 Bare Bones*, 32-bit örnek). **Öneri:** Aşama 8'i birebir eşlemeyle bitir; Aşama 12 başlarken kararı yeniden değerlendir.
**Kavramlar:** 4 seviyeli sayfalama (PML4→PDPT→PD→PT), sayfa bayrakları (P, RW, US, PWT, PCD, PS, **NX**: `EFER.NXE`), `invlpg`, CR3 yükleme, #PF hata kodu bitleri (✅ OSDev *Paging* — **bu sayfa 32-bit**, 4 seviye için SDM 3A Böl. 4).
**Yapılacaklar:** PMM'den tablo sayfaları al; kernel'i 4 KiB sayfalarla eşle (`.text` R-X, `.rodata` R--, `.data/.bss` RW-NX); alt 1 MiB'ı (sadece gerekenleri) ve adres 0'ı eşleme; framebuffer'ı **PCD (önbelleksiz)** ile eşle (bootloader'ın write-back eşlemesi cihaz belleği için yanlış, bkz. `docs/02` §7.8); `CR3`'ü yükle; `#PF` işleyicisi CR2'yi yazsın.
**Doğrulama:** `NULL` okuma artık #PF verir (Aşama 5'te vermiyordu); `.text`'e yazmak #PF; `map_page`/`unmap_page` testleri; ekran bozulmadan çalışıyor.
**Tuzak:** CR3'ü yüklemeden önce **şu an çalışan kod, yığın, boot_info, framebuffer ve IDT/GDT**'nin yeni tablolarda eşli olduğundan emin ol; aksi halde anında triple fault.
**YAPMA:** demand paging, swap, copy-on-write, huge page yönetimi, ASLR.

## Aşama 9 — Heap (`kmalloc`/`kfree`)

**Amaç:** Değişken boyutlu bellek: `kmalloc(n)`, `kfree(p)`.
**Yaklaşım (öneri):** PMM'den (veya Aşama 8 sonrasında eşlenen bir bölgeden) sabit bir bölge al; **blok başlığı** (boyut, kullanımda mı) + **ilk uyan** (first-fit) + serbest bırakırken **komşu birleştirme**. 16 bayt hizalama.
**Doğrulama:** `selftest`: karışık ayır/bırak deseni, çift `kfree` yakalanır (başlık sihirli sayısı), kullanım sonrası bozulma için kanarya. Parçalanma testi: ayır-bırak 1000 tur sonra büyük blok yine ayrılabiliyor.
**YAPMA:** slab, boyut sınıfları, per-CPU önbellek, `realloc` (gerekmedikçe). Basit ve doğru > hızlı.

## Aşama 10 — Klavye (PS/2) ve komut satırı

**Amaç:** Tuş okuma ve küçük bir kabuk (`help`, `mem`, `ticks`, `clear`, `echo`, `reboot`).
**⚠️ Bu oturumda *PS/2 Keyboard* OSDev sayfası açılamadı.** Aşağıdakiler genel bilgidir; kodu yazmadan önce sayfayı veya Osdev-Notes'un PS/2 bölümünü oku ve QEMU'da dene.
- 📚 Veri portu 0x60, durum/komut portu 0x64; klavye IRQ1'dir (usta PIC'in vektör 0x21'i); işleyici portu 0x60'tan **bir** tarama kodu okur ve EOI gönderir.
- 📚 Varsayılan olarak çoğu sistem/QEMU 8042 çevirmesiyle "set 1" kodlar verir; tuş bırakma kodu = basma kodu | 0x80. Çok baytlı (0xE0 önekli) tuşlar vardır. Önce yalnızca harf/rakam/Enter/Backspace/Shift destekle.
- Tarama kodu → karakter tablosu (US-QWERTY ile başla). **Türkçe Q düzeni** (ç ğ ı ö ş ü) için ayrı tablo; font Türkçe'yi çizebiliyor (Aşama 4), asıl iş tuş eşlemesi — isteğe bağlı bir son adım yap.
- Giriş tamponu (halka tampon): kesme işleyici yazar, kabuk okur. Satır düzenleme: Backspace, Enter.
- `reboot`: 📚 klavye denetleyicisine sıfırlama komutu (0xFE → 0x64) ya da kasıtlı triple fault.
**Doğrulama:** QEMU penceresinde yaz → ekranda görünür; `-display none` iken test için tarama kodları `sendkey` (QEMU monitörü) ile gönderilebilir 📚.
**YAPMA:** USB klavye, tuş tekrar hızı ayarı, geçmiş/otomatik tamamlama, çoklu dil, ANSI giriş dizileri.

## Aşama 11 — Görevler ve zamanlayıcı (scheduler)

**Amaç:** Birden çok çekirdek-iş parçacığı (kernel thread); `task_create(fn)`, `yield()`, sonra tik ile zorla değiştirme.
**Kavramlar:** görev kontrol bloğu (TCB), bağlam değiştirme (✅ OSDev *Context Switching*: long mode'da donanımsal görev değiştirme yok; yazılımla yapılır), görev başına çekirdek yığını, round-robin.
**Yaklaşım:** Önce **işbirlikçi**: `switch_to(old, new)` asm'de yalnızca System V'in callee-saved yazmaçlarını (rbx, rbp, r12–r15) ve RSP'yi değiştirir (diğerlerini derleyici zaten çağrı sınırında korur 📚). Çalışınca PIT işleyicisinden `yield` çağırarak **kesintili (preemptive)** yap. Görev bitişi: `task_exit`.
**Doğrulama:** iki görev ekrana A ve B basar; sıralı geçiş görülür; birinin sonsuz döngüsü diğerini engellemiyor (preemptive olunca).
**Tuzak:** Kesme işleyicisi içinde bağlam değiştirmek yığın çerçevesini bozabilir; önce işbirlikçi sürümü sağlam yap. Yığın ayırırken hizalama (16 bayt) ve koruyucu sayfa.
**YAPMA:** öncelik sınıfları, çok çekirdek (SMP), uyku kuyrukları (gerekene kadar), kilit çeşitleri (tek çekirdekte kesme kapatma yeter).

## Aşama 12 — Kullanıcı modu ve sistem çağrıları

**Amaç:** Ring 3'te bir program çalıştırmak; `int 0x80` ile `write` gibi 2-3 sistem çağrısı.
**Kavramlar:** ayrıcalık halkaları, GDT'ye kullanıcı kod/veri (DPL 3), **TSS ve RSP0** (✅ OSDev *Getting to Ring 3*: ring 3'ten kesme geldiğinde CPU'nun kullanacağı çekirdek yığını; **sayfa 32-bit**, long mode için SDM), `iretq` ile ring 3'e atlama, sayfalarda **U/S biti**, kullanıcı işaretçilerini doğrulama.
**Yaklaşım:** (1) GDT + TSS. (2) Kullanıcı kodunu **düz binary** olarak çekirdeğe göm ya da diskten oku; ayrı sayfalara kopyala (U=1). (3) `iretq` ile ring 3. (4) `int 0x80` kapısı **DPL=3**; sistem çağrı numarası RAX. (5) Daha sonra isteğe bağlı: `syscall/sysret` (MSR'lar STAR/LSTAR/SFMASK, GDT sırası kısıtlı 📚).
**Doğrulama:** kullanıcı programı `write(1, "merhaba")` çağırır → ekranda; kullanıcı programı çekirdek belleğine yazmaya çalışınca #PF (çekirdek çökmez, görev sonlanır).
**Tuzak:** TSS.RSP0'ı **görev değişiminde** güncelle (✅ OSDev bunu uyarır). Sistem çağrısında kullanıcı işaretçisini doğrudan çekirdekte kullanma; sınırları denetle.
**YAPMA:** ELF yükleyici (ilk sürümde düz binary yeter), `fork/exec`, sinyaller, dinamik bağlama.

## Aşama 13 — Disk ve dosya sistemi (isteğe bağlı)

**Amaç:** Diskten bir dosya okumak.
**Yaklaşım:** (1) ATA PIO sürücüsü, **LBA28 okuma** (✅ OSDev *ATA PIO Mode*: veri 0x1F0, durum/komut 0x1F7, komut 0x20; BSY=0 ve DRQ=1 bekle; `rep insw`; yavaş ama basit). (2) Dosya sistemi: **salt-okunur tar benzeri** (Osdev-Notes'un dosya sistemi bölümü ✅ bir "tar dosya sistemi" anar) ya da FAT16; yalnızca okuma. Bu proje için tar benzeri en sade yoldur.
**Not:** QEMU'ya ikinci bir disk eklemenin kesin komutu ve hangi IDE yoluna düşeceği **bu oturumda doğrulanmadı** ⚠️ → denerken yoklayıp kanıtla.
**YAPMA:** yazma desteği, önbellek, bölüm tablosu ayrıştırma, AHCI/NVMe, sanal dosya sistemi katmanı.

## Sonrası (şimdilik kapsam dışı)
- **ACPI / APIC / SMP:** Yeni yükleyici RSDP vermez. Gerekirse kernel `"RSD PTR "` imzasını EBDA'da ve `0xE0000–0xFFFFF` aralığında 16 bayt hizasında arar 📚 (ACPI belirtiminden doğrula).
- **Ağ, USB, grafik sürücüleri, ses:** büyük işler; bitirme projesi kapsamını aşar.
- **UEFI desteği geri gelsin mi?** İstenmiyor. Gerekirse `boot_info` sözleşmesi zaten firmware'den bağımsız; ayrı bir yükleyici aynı yapıyı doldurur.
- **Raspberry Pi / aarch64:** karar verilene kadar yazma. Karar için gerekenler: Pi modeli, açılış yöntemi (firmware → kernel8.img), `arch/aarch64/` ve `boot_info` sürüm 3 (DTB). Kaynak: xv6-riscv kitabı kavramlar için; **Pi'ye özgü kaynaklar bu araştırmada incelenmedi**.

## Tez için dürüst özet
Aşama 5-8 işletim sisteminin "çekirdek" kısmıdır (donanım ve bellek); Aşama 9-10 kullanılabilirlik; 11-12 çok görevli/korumalı sistem; 13 kalıcılık. Süre kısıtlıysa 5-9 + 10 ile **çalışan, savunulabilir** bir sistem elde edilir; 11-12 "ileri çalışma" olarak anlatılabilir. Hangi aşamada durulacağı kullanıcının kararıdır.
