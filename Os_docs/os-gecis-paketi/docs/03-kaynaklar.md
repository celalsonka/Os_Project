# 03 — Kaynaklar (araştırma özeti)

Bu belge Claude'un bir konuyu **araştırırken nereye bakacağını** ve her kaynağa **ne kadar güvenilebileceğini** söyler.
Araştırma 2026-11-26'da yapıldı. Her kaynağın yanında durum etiketi var:

- ✅ **açıldı** — sayfa bu araştırmada açılıp okundu; aşağıdaki özet o okumaya dayanır.
- ⚠️ **açılmadı** — sayfa araç hatası yüzünden açılamadı; adı/yeri bilinen bir kaynak ama içeriği doğrulanmadı. Kullanmadan önce doğrudan okunmalı.
- 📚 **tanınan kaynak** — bu oturumda açılmadı; yaygın olarak bilinen referans. İçeriği için kendi okumanı yap.

> **Dürüstlük notu (tez için):** Araştırma sırasında projelerin **README ve açıklama sayfaları** okundu, kaynak kodlarının tamamı değil.
> Aşağıdaki "ne öğretir" satırları o sayfalardaki tanıma dayanır. Bir projenin kodunu "şöyle çalışıyor" diye anlatmadan önce ilgili dosyayı gerçekten oku.
> Başkasının kodunu kopyalama; oku, anla, kendin yaz ve kaynağı yorumda an (`CLAUDE.md` kural 8).

## 1. Bu proje için asıl kaynaklar (önce bunlara bak)

| Konu | Kaynak | Durum | Ne için |
|---|---|---|---|
| Kendi yükleyicini yazmak | OSDev: [Rolling Your Own Bootloader](https://wiki.osdev.org/Rolling_Your_Own_Bootloader) | ✅ | Yükleyicinin görevleri: kernel'i belleğe al, mod değiştir, devret. 512 B boot sektörü + "ikinci aşama"; INT 13h ile okuma; bellek/video bilgisi toplama; GDT; CR0.PE. Sayfa **protected mode'daki C kernel'i** varsayar, long mode'u ve E820'yi adıyla anmaz. |
| A20 hattı | OSDev: [A20 Line](https://wiki.osdev.org/A20_Line) | ✅ | Üç yöntem (BIOS INT 15h, 8042 klavye denetleyicisi, Fast A20 port 0x92), test yöntemleri, önerilen deneme sırası. |
| Bellek haritası | OSDev: [Detecting Memory (x86)](https://wiki.osdev.org/Detecting_Memory_(x86)) | ✅ | INT 15h EAX=E820; liste sırasız olabilir, çakışabilir, uzunluğu 0 olabilir; ACPI 3.0 ek özniteliğinin bit 0'ı temizse girdi yok sayılmalı. |
| Framebuffer (BIOS) | OSDev: [VESA Video Modes](https://wiki.osdev.org/VESA_Video_Modes) | ✅ | VBE 4F00/4F01/4F02, mod bilgisi bloğu, doğrusal framebuffer bit'i (0x4000), pitch, gerçek donanım uyarıları. Sayfa `PhysBasePtr` adını kullanmaz (alan adı: `LFBAddress`/`framebuffer`); ayrıntı için VBE belirtimi gerekir. |
| Long mode'a geçiş | OSDev: [Setting Up Long Mode](https://wiki.osdev.org/Setting_Up_Long_Mode) | ✅ | CPUID kontrolü (EFLAGS bit 21; sonra 0x80000001 EDX bit 29), PAE tabloları, CR4.PAE, EFER.LME (MSR 0xC0000080), CR0.PG, 64-bit GDT + far jump. Sayfanın örneği yalnızca ilk 2 MiB'ı eşler; bizimki 4 GiB. |
| Sık yapılan hatalar | OSDev: [Beginner Mistakes](https://wiki.osdev.org/Beginner_Mistakes) | ✅ | Kendi yükleyicide en sık hata: diskten **çok az sektör okumak**. Düz binary ve cross-compiler'sız derlemeyi "kısayol" sayar (bkz. `docs/02` §9, bilinçli risk). |
| Derleyici | OSDev: [GCC Cross-Compiler](https://wiki.osdev.org/GCC_Cross-Compiler), [Bare Bones](https://wiki.osdev.org/Bare_Bones) | ✅ | Neden cross-compiler önerilir; freestanding bayrakları; özel linker script. Bare Bones **32-bit i686 + Multiboot/GRUB** anlatır → bu projede yalnızca derleyici/linker fikirleri geçerlidir, Multiboot kısmı **geçerli değildir**. |
| Hata ayıklama | OSDev: [Kernel Debugging](https://wiki.osdev.org/Kernel_Debugging), [QEMU](https://wiki.osdev.org/QEMU); [QEMU gdbstub belgesi](https://www.qemu.org/docs/master/system/gdb.html) | ✅ | `-s -S`, `target remote :1234`, `-d int`, `-no-reboot`, `-monitor`. OSDev sayfaları gerçek mod/`hbreak`/triple fault'u anlatmaz; bunlar için `docs/05`. QEMU belgesi: gdb varsayılan olarak sanal adresle okur, fiziksel için `maintenance packet Qqemu.PhyMemMode:1`; tek adımlamada IRQ'lar varsayılan kapalıdır; gdb soketi kimlik doğrulamasızdır. |
| Intel / AMD kılavuzları | Intel SDM Cilt 3A (Sistem Programlama), AMD64 APM Cilt 2 | 📚 | Sayfalama, long mode, GDT/IDT, MSR'lar için **asıl** referans. OSDev ile çelişirse bunlar kazanır. Güncel bağlantı için "Intel SDM" ve "AMD64 Architecture Programmer's Manual Volume 2" diye aranır (bağlantı bu oturumda doğrulanmadı). |

## 2. Benzer bitirme/öğrenme projeleri (karşılaştırma için)

| Proje | Durum | Ne öğretir / not |
|---|---|---|
| [rust-osdev/bootloader](https://github.com/rust-osdev/bootloader) | ✅ (README) | Sayfaya göre **yalnızca BIOS** (UEFI'den bahsetmez); aşamalar: stage 1 (yığın, A20, kalanı diskten yükle) → stage 2 (mod ayarı, kernel yükleme, **E820**, protected mode) → stage 3 (CPUID/long mode, ilk sayfa tabloları, sayfalama, long mode). **Bizim 2 aşamamızla aynı iş bölümünün 3 aşamalı hali.** Kernel'e bir `BootInfo` yapısı verir. Rust'ta; sadece mimari karşılaştırma. |
| [johndoe31415/toy_x64_bootloader](https://github.com/johndoe31415/toy_x64_bootloader) | ✅ (README) | BIOS'tan long mode'a geçen küçük eğitim yükleyicisi: MBR (440 B) → protected mode → PAE/PML4/LME/sayfalama → 64-bit GDT → long mode. **Lisans GPL-3** (kodunu kopyalamak lisans yükümlülüğü getirir → kopyalama). AT&T sözdizimi ve C. |
| [ReturnInfinity/Pure64](https://github.com/ReturnInfinity/Pure64) | ✅ (README) | Makineyi "tam 64-bit" duruma getiren bağımsız yükleyici (BareMetal OS'tan çıktı), NASM ile derlenir; kernel'e bir **bilgi tablosu** (RAM, bellek düzeni, çekirdek sayısı/APIC) bırakır — bizim `boot_info`'nun benzeri. BIOS/UEFI desteği, lisans ve dil bu sayfadan **doğrulanamadı**. |
| [Philipp Oppermann: Writing an OS in Rust](https://os.phil-opp.com/) | ✅ | x86_64 çekirdek öğreticisi. Yazı sırası: bağımsız binary → minimal kernel → VGA metin → test → CPU istisnaları → double fault → donanım kesmeleri → sayfalamaya giriş → sayfalama uygulaması → heap → ayırıcı tasarımları → async/await. **Bizim yol haritasının sırasıyla (kesme → sayfalama → heap) örtüşür**, kavramlar dilden bağımsız. Önyükleme için `bootloader` crate'ine dayanır (biz kendimiz yazıyoruz). |
| [dreamos82/Osdev-Notes](https://github.com/dreamos82/Osdev-Notes) | ✅ (README) | Kitap biçiminde notlar: derleme/boot protokolleri, mimari ve temel sürücüler (GDT, kesmeler, ACPI, APIC, zamanlayıcı, PS/2), video (framebuffer), bellek yönetimi, zamanlama, kullanıcı alanı, IPC, dosya sistemi, ELF yükleme. **Bölüm sırası `docs/04` ile örtüşür.** Proje Codeberg'e taşınmış (GitHub yansıma). Lisans **CC BY-NC 4.0** (alıntı yaparsan kaynak göster; ticari kullanım yok). Çoğu bölüm Limine/UEFI varsayar; bizim BIOS yükleyicimiz için yalnızca konsept okunur. |
| [mit-pdos/xv6-public](https://github.com/mit-pdos/xv6-public) | ✅ (README) | Unix v6'nın küçük yeniden yazımı, **x86 (32-bit; i386 araç zinciri)**. README: x86 sürümü artık bakım görmüyor, ekip RISC-V'ye geçti. Küçük, okunabilir kernel örneği olarak değerli; 32-bit olduğundan doğrudan örnek değil. |
| [mit-pdos/xv6-riscv](https://github.com/mit-pdos/xv6-riscv) + [xv6 kitabı (PDF, rev3, 2022)](https://pdos.csail.mit.edu/6.828/2023/xv6/book-riscv-rev3.pdf) | ✅ | Kitap bölümleri: işletim sistemi arayüzleri, organizasyon, sayfa tabloları, tuzaklar/sistem çağrıları, kesmeler/sürücüler, kilitleme, zamanlama, dosya sistemi, eşzamanlılık. **Kavramları anlatım kalitesi çok yüksek**; mimari RISC-V olduğundan kod değil **anlatım** için oku (ilerideki Pi/aarch64 kararı için de faydalı). |
| [nuta/operating-system-in-1000-lines](https://github.com/nuta/operating-system-in-1000-lines) · site: https://1000os.seiya.me/ | ✅ (README) | "Yaklaşık 1000 satırda OS" kitabı: çekirdek, kullanıcı programları, kabuk. Depo sayfası mimariyi **söylemiyor** (bu belgede RISC-V olduğu **doğrulanmadı**). "Küçük tut" hedefi için ilham; sadelik felsefesi bizimle uyumlu. |
| [OSTEP — Operating Systems: Three Easy Pieces](https://pages.cs.wisc.edu/~remzi/OSTEP/) | ✅ | Ücretsiz ders kitabı: sanallaştırma (CPU, bellek), eşzamanlılık, kalıcılık (disk, dosya sistemi). Tez metni ve kavramsal arka plan için en iyi tek kaynak; kod değil kavram. |

### 2b. Yöntem ve ders kaynakları (`docs/07`, `docs/08`, `docs/09` için)
Ayrıntılı çıkarımlar `docs/07`'de. Burada yalnızca bağlantılar ve durum:

| Kaynak | Durum | Not |
|---|---|---|
| [SerenityOS](https://github.com/SerenityOS/serenity) ve [kodlama stili](https://raw.githubusercontent.com/SerenityOS/serenity/master/Documentation/CodingStyle.md) | ✅ (README, stil belgesi) | Sıfırdan sistem; BSD-2. Stil belgesi bu projeye uyarlanabilir öneriler içerir (`docs/08` §6). Dizin içerikleri ve test düzeni sayfadan **doğrulanamadı**. (GitHub sayfası art arda istekte hız sınırına takıldı; ham dosya adresi açıldı.) |
| [ToaruOS](https://github.com/klange/toaruos) | ✅ (README) | Kendi çekirdek/libc/önyükleyici; BIOS ve EFI yükleyicileri `boot/`'ta; NCSA lisansı. |
| [Redox OS](https://github.com/redox-os/redox), [Redox Kitabı](https://doc.redox-os.org/book/) | ✅ (README, kitap giriş sayfası) | Mikro çekirdek, Rust. QEMU/test süreci sayfalardan doğrulanamadı. |
| [MIT 6.1810](https://pdos.csail.mit.edu/6.1810/) | ✅ | Laboratuvar sırası (yardımcı programlar … mmap). Not/test ayrıntısı sayfada yok. |
| [MIT 6.828 JOS genel bakış (2018)](https://pdos.csail.mit.edu/6.828/2018/overview.html) | ✅ | Lab 1-6 sırası ve dersin hedefi. |
| [Pintos (Stanford CS140)](https://web.stanford.edu/class/cs140/projects/pintos/pintos.html) | ✅ (yalnızca içindekiler) | Dört proje; "Testing" ve "Design" değerlendirme bölümleri. |
| [Project Oberon](https://projectoberon.net/) | ✅ | Tek kişinin bütün sistemi kavrayabileceği sadelik; kitapla belgelenmiş. Satır sayısı (12.277) **ikincil kaynaktandır**: [bir inceleme yazısı](https://dercuano.github.io/notes/oberon.html). |
| [Linux ilk duyuruları (CMU arşivi)](https://www.cs.cmu.edu/~awb/linux.history.html) | ✅ | Hobi/öğrenme amacı, 0.01'in çalışmaması. |
| [MINIX 3](https://www.minix3.org/) · [seL4 Hakkında](https://sel4.systems/About/) · [seL4 Doğrulama](https://sel4.systems/Verification/) | ✅ | Mikro çekirdek felsefesi; seL4'ün doğrulama varsayımları (assembly, önyükleme kodu, donanım, DMA kapsam dışı). Çekirdek boyutu bu sayfalarda **yok**. |
| OSDev: [Getting Started](https://wiki.osdev.org/Getting_Started), [Required Knowledge](https://wiki.osdev.org/Required_Knowledge) | ✅ | Başlangıç sırası, kaçınılacaklar, gerekli bilgi. |
| [Phil Opp: Testing](https://os.phil-opp.com/testing/) | ✅ | QEMU `isa-debug-exit`, seri çıktı, başsız test, zaman aşımı. Bu yöntemin QEMU kısmı bizim kernel'de **denendi** (`docs/08` §2.4). |

## 3. Aşama başına OSDev sayfaları (`docs/04` ile birlikte kullan)

| Konu | Sayfa | Durum | Çıkarılan bilgi |
|---|---|---|---|
| IDT / istisnalar | [Interrupt Descriptor Table](https://wiki.osdev.org/Interrupt_Descriptor_Table) | ✅ | 64-bit kapı 16 bayttır (ofset 3 parçaya bölünür, seçici, IST, tip, DPL, present, kalan 4 bayt 0). `LIDT` = (boyut−1: 16 bit, taban: 64 bit). Kapı tipleri 0xE (kesme kapısı, IF'i kapatır) ve 0xF (tuzak kapısı). Dönüş `iretq`. Eksik/yanlış kapı → #GP; kapıdaki seçici 64-bit kod segmentini göstermeli. |
| İstisna listesi | [Exceptions](https://wiki.osdev.org/Exceptions) | ⚠️ | Açılmadı. Alternatif: Intel SDM Cilt 3A Böl. 6 (kesme ve istisna işleme). |
| GDT | [Global Descriptor Table](https://wiki.osdev.org/Global_Descriptor_Table) | ⚠️ | Açılmadı. Alternatif: Intel SDM Cilt 3A Böl. 3 + bu projenin `docs/02` §7.5 tablosu. |
| PIC | [8259 PIC](https://wiki.osdev.org/8259_PIC) | ✅ | Neden yeniden eşlenir: varsayılan IRQ vektörleri (0x08–0x0F) CPU istisnalarıyla çakışır; usta 0x20, köle 0x28'e taşınır. Portlar 0x20/0xA0 (komut), 0x21/0xA1 (veri). ICW1–ICW4. Sonlandırma: EOI (0x20); IRQ 8–15 için hem köleye hem ustaya. Sahte IRQ 7/15: ISR'ye bak, ayarlı değilse yok say. APIC'e geçerken PIC'i 0xFF ile maskele. |
| PIT | [Programmable Interval Timer](https://wiki.osdev.org/Programmable_Interval_Timer) | ✅ | Taban frekansı ≈1.193182 MHz; kanal 0 → IRQ0; veri portları 0x40–0x42, komut 0x43; frekans = 1193182 / bölen; örnek komut baytı 0x34 (kanal 0, düşük+yüksek bayt, mod 2). Mod 2 ince ayar için önerilir. |
| Sayfalama | [Paging](https://wiki.osdev.org/Paging) | ✅ (kısmen) | Sayfa **32-bit iki seviyeli** sayfalamayı anlatır, 4 seviyeli (long mode) girdileri anlatmaz. Geçerli kavramlar: `invlpg`, CR3 yeniden yüklemesi TLB'yi boşaltır, Global bit, higher-half için çift eşleme, sayfa hatasında CR2 = hatalı adres, hata kodu bitleri. Önbellek bitleri (PCD/PWT) MMIO için önemli. 4 seviye için SDM Cilt 3A Böl. 4. |
| Higher half | [Higher Half x86 Bare Bones](https://wiki.osdev.org/Higher_Half_x86_Bare_Bones) | ✅ | Linker betiği sanal adresi (+0xC0000000) ve yük adresini (`AT()`) ayırır; erken tablolar hem kimlik hem üst yarı eşlemesi yapar; sayfalama açılınca üst yarıya atlanır, kimlik eşlemesi kaldırılır. 32-bit örnek; 64-bit için adresler farklıdır. **Bu proje için şimdilik gerekmez** (kernel 0x100000'da kimlik eşlemeli). |
| Fiziksel sayfa ayırıcı | [Page Frame Allocation](https://wiki.osdev.org/Page_Frame_Allocation) | ✅ | Bitmap (sıkışık, arama O(N)), yığın/serbest liste (O(1), "bu sayfa boş mu?" zor), buddy (bitişik blok hızlı, daha çok kayıt). **Bu sayfa BIOS bellek haritasından hiç bahsetmez** → harita kullanımı için `docs/02` §7.3 ve `docs/04` Aşama 7. |
| Görev değiştirme | [Context Switching](https://wiki.osdev.org/Context_Switching) | ✅ | Kaydedilecek durum: yazmaçlar, bayraklar, CR3, FPU/SSE. Long mode'da donanımsal görev değiştirme yok → yazılımla yapılır. CR3 değişince TLB boşalır. TSS'deki RSP0 ayrıcalık değişiminde yığın adresini verir. Sayfa x86_64'e özel liste vermez. |
| Ring 3 | [Getting to Ring 3](https://wiki.osdev.org/Getting_to_Ring_3) | ✅ (kısmen) | Kullanıcı kod/veri tanımlayıcıları (DPL 3), TSS + `ltr`, kernel yığın adresi (ESP0/RSP0); görev değişince güncellenmeli. Sayfa **32-bit** (`iret`, `sysexit`); `iretq`/`sysretq` ve x86_64 ayrıntıları için SDM. |
| Disk (PIO) | [ATA PIO Mode](https://wiki.osdev.org/ATA_PIO_Mode) | ✅ | Birincil veri yolu: veri 0x1F0, durum/komut 0x1F7; LBA28 okuma = komut 0x20, LBA48 = 0x24; BSY'nin temizlenip DRQ'nun kurulmasını yokla; `rep insw`; yavaş ama basit. IDENTIFY (0xEC) ile sürücü varlığı. |
| Klavye (PS/2) | [PS/2 Keyboard](https://wiki.osdev.org/PS/2_Keyboard) | ⚠️ | Açılmadı. Bilinen ayrıntılar (portlar 0x60/0x64, IRQ1) `docs/04`'te "doğrulanmadı" olarak işaretli; kodu yazmadan önce sayfayı/Osdev-Notes'un PS/2 bölümünü oku. |
| INT 13h | [Disk access using the BIOS (INT 13h)](https://wiki.osdev.org/Disk_access_using_the_BIOS_(INT_13h)) | ⚠️ | Açılmadı. DAP biçimi ve AH=42h davranışı **QEMU/SeaBIOS'ta denenerek** doğrulandı (`referans/boot/stage1.asm`); gerçek BIOS uyumluluğu (uzantı yoklaması `AH=41h`, sektör sınırı) bu sayfadan doğrulanmalı. |

## 4. Araştırma yöntemi (Claude için)

1. **Önce yerel:** `docs/` ve `referans/` içinde ara. Cevap oradaysa dışarı çıkma.
2. **Sonra mimari-doğru kaynak:** x86_64 + BIOS + long mode için OSDev sayfaları (yukarıdaki ✅'ler), kesin davranış için Intel SDM. 32-bit (i686/Multiboot) örneklerin **hangi kısmının** 64-bit'e uyduğunu açıkça belirt.
3. **Sonra karşılaştırma:** Aynı konuyu bir de rust-osdev/bootloader, Pure64 veya Osdev-Notes ile karşılaştır; farklı yapıyorlarsa farkı kullanıcıya göster.
4. **Doğrula:** Bulduğun bilgiyi QEMU'da dene (belleği `xp` ile oku, GDB, seri log). Denemeden "böyle çalışır" deme.
5. **Belirsizlik:** Kaynaklar çelişirse veya sayfa açılmazsa bunu yaz; tahmin yürütme. Uydurma yazmaç/ofset yok.
6. **Atıf:** Esinlendiğin kaynağı kodda tek satır yorumla an (`; Kaynak: OSDev "A20 Line"`), kopyalama; GPL kodu (toy_x64_bootloader) ve CC BY-NC içeriği (Osdev-Notes) kopyalanamaz/değiştirilerek dağıtılamaz.

## 5. Bu kaynak listesinin sınırları
- Araç hataları nedeniyle şu sayfalar **açılamadı**: OSDev *Exceptions*, *Global Descriptor Table*, *PS/2 Keyboard*, *Disk access using the BIOS (INT 13h)*, *Expanded Main Page*. Bunlar listede ⚠️ ile işaretli; kullanıcının tarayıcıda açıp kontrol etmesi gerekebilir.
- GitHub projelerinin yalnızca README/açıklama sayfaları okundu; kod kalitesi, güncellik ve lisans ayrıntıları için (özellikle Pure64, 1000-lines) depodaki LICENSE dosyalarına bak.
- Güncellik: OSDev wiki topluluk tarafından düzenlenir; sayfalar zamanla değişebilir. Bu belge 2026-11-26 tarihli okumayı yansıtır.
