# 05 — Hata ayıklama rehberi

**Temel kural (kullanıcı kuralı):** hata olursa **tahminle kod değiştirme**. Sırası: (1) belirtiyi topla, (2) nedenini açıkla, (3) kullanıcıya söyle, (4) düzelt, (5) aynı testle doğrula.
Bu belgedeki komutların çoğu QEMU 8.2 + SeaBIOS + GDB ile bu projenin referans uygulamasında **gerçekten denenmiştir**; denenmeyenler "📚" ile işaretlidir.

## 1. Hangi araç, ne zaman?

| Belirti | İlk bakılacak yer |
|---|---|
| Hiçbir şey yazmıyor / BIOS "Boot failed" | §4 (boot sektörü), §3.1 (q35 imaj boyutu) |
| Ekran siyah ama seri portta yazı var | Framebuffer: `boot_info.fb` (§3.2), VBE (docs/02 §7.4) |
| Makine sürekli yeniden başlıyor | **Triple fault** → §6 |
| Kernel'e geçildi mi bilmiyorum | Seri port kontrol noktaları (§2.3) + GDB `hbreak kernel_main` (§7) |
| `make test` zaman aşımı | `build/x86_64/serial.log` son satırları, `build/x86_64/monitor.log` |
| Garip değerler (bozuk `boot_info`) | `_Static_assert` uyarıları, `xp /16gx 0x9000` (§3.2) |
| Derleme hatası | Önce tam hata metnini oku; hata ilk görünen satırdadır |

## 2. Temel araçlar

### 2.1 Seri port logu (en önemli araç)
`-serial file:build/x86_64/serial.log` ya da `./run.sh` (terminale yazar). Kernel `kprintf` ile hem ekrana hem seriye yazar. Ekran çalışmasa da seri çalışır.

### 2.2 QEMU monitörü
Terminalde: `qemu-system-x86_64 ... -monitor stdio` (seri için ayrı: `-serial file:serial.log`). Pencereli modda Ctrl+Alt+2 monitöre geçer (Ctrl+Alt+1 ekrana).

| Komut | Ne yapar | Denendi |
|---|---|---|
| `info registers` | Yazmaçlar (RIP, CR0/3/4, EFER, CS...) — hangi modda olduğunu gösterir | ✅ |
| `xp /10gx 0x9000` | **Fiziksel** bellekten 10 adet 8 baytlık sözcük, onaltılık | ✅ |
| `x /10i $rip` | Sanal adreste komut çözümü (bu komutun sanal adresle çalıştığını unutma) | 📚 |
| `screendump x.png -f png` | Ekran görüntüsü. **`-f png` yazmazsan PPM çıkar** (uzantı png olsa bile) | ✅ |
| `info mem` / `info tlb` | Sayfa tabloları / TLB (Aşama 8'de çok işe yarar) | 📚 |
| `stop` / `cont` / `quit` | Duraklat / devam / çık | ✅ |

### 2.3 Kontrol noktaları: seri portta harf
Stage 2'de ekran/BIOS çağrıları çalışmasa bile **0x3F8 portuna** harf yazmak her modda çalışır:
```nasm
mov dx, 0x3F8       ; COM1 veri portu
mov al, 'L'
out dx, al
```
Her büyük adımdan sonra bir harf bırak (örnek: `A`=A20 açıldı, `M`=bellek haritası, `V`=VBE, `P`=protected mode, `L`=long mode). Log'da hangi harfte kaldığı **hatanın nerede olduğunu** gösterir. Kernel'e geçiş (G4) doğrulanınca bunları sil (`docs/06`).
(Seri port baud/ayar gerektirmeden QEMU'da çalışır; gerçek donanımda UART kurulumu ister.)

### 2.4 QEMU'nun kendi günlüğü
`-d int,cpu_reset -no-reboot -D qemu.log` (✅ OSDev *QEMU* sayfası `-d int` ve `-no-reboot`'u anlatır): kesme/istisna zinciri ve CPU sıfırlaması `qemu.log`'a yazılır; `-no-reboot` triple fault'ta makineyi yeniden başlatmak yerine durdurur, böylece monitörle durumu inceleyebilirsin.

### 2.5 Disassembly: yazdığın ikilinin gerçekte ne olduğuna bak
```
# 16-bit boot sektörü (real mode) — org 0x7C00 olduğundan --adjust-vma gerekli
objdump -D -b binary -m i8086 --adjust-vma=0x7c00 build/x86_64/stage1.bin | less
# 64-bit kernel
objdump -d build/x86_64/kernel.elf | less
nm -n build/x86_64/kernel.elf | head        # sembol adresleri (_start 0x100000 olmalı)
od -A x -t x1 -j 510 -N 2 build/x86_64/os.img   # boot imzası: 0001fe ... 55 aa çıkmalı (coreutils; hexdump gerekmez)
```

## 3. Belirli sorunlar

### 3.1 "Boot failed: could not read the boot disk" (SeaBIOS)
Neden (bu projede **yaşandı**): `-machine q35`'te SeaBIOS çok küçük imajı okuyamadı (~256 KiB'tan küçük başarısız, 512 KiB çalıştı). Çözüm: imajı 1 MiB'a tamamlamak (`truncate -s %1M`). `pc` makinesinde (varsayılan) sorun yoktu. Başka sebepler: 0x1FE-0x1FF'de `55 AA` yok, imaj bulunamadı, `-drive format=raw` verilmemiş.

### 3.2 `boot_info` bozuk / alanlar yanlış
```
xp /16gx 0x9000
```
Beklenen çıktının tamamı `docs/01` G2'de (gerçek çıktı). Özet (QEMU `pc`, 256M): 0x9000'da `0x4f464e49544f4f42` ("BOOTINFO" küçük-endian), sonra sürüm=2, `fb.base`=`0xfd000000`, boyut `0x300000`; genişlik 0x400 ve yükseklik 0x300 aynı 64-bit sözcükte (`0x0000030000000400`); pitch 0x1000 ve bpp 0x20 aynı sözcükte (`0x0000002000001000`); ofset 56'da bölge sayısı (`pc`'de 7, `q35`'te 9); ofset 64'ten itibaren 24 baytlık E820 girdileri.
`_Static_assert` derleme anında ofset uyuşmazlığını yakalar; yakalamıyorsa asm'deki `BI_*` sabiti ile C yapısı farklı derlenmiştir (`docs/02` §8).

### 3.3 Kernel'e geçiyor ama hemen çöküyor
1. `nm kernel.elf | grep -w _start` → `100000` değilse atlama yanlış adrese gider (`entry.asm` bölümü `.text.entry` mi? linker script'te `*(.text.entry)` en önde mi?).
2. `.bss` sıfırlanıyor mu? (`objcopy -O binary` `.bss`'i dosyaya koymaz; `entry.asm` sıfırlamalı.)
3. Yığın kuruldu mu, 16 bayt hizalı mı? (`entry.asm`)
4. `rdi` = 0x9000 mi? (§7'deki GDB denemesi.)

### 3.4 Ekran siyah, seri çalışıyor
`boot_info.fb.base == 0` ise VBE modu bulunamamıştır (kernel yalnızca seriye yazar). Değilse `fb.base`, pitch, bpp, renk kaydırmalarını seri logda yazdır ve `screen.png`'yi aç. Not: parlak renkler küçük ölçekte beyaz görünebilir; şüphede PNG'deki piksel değerlerine bak.

## 4. Boot sektörü hataları (G1)
- Hiç yazı yok: segmentleri sıfırladın mı (`DS=ES=SS=0`)? `org 0x7C00` var mı? İmza `dw 0xAA55` mi (küçük-endian: baytlar `55 AA`)? Stage 1 510 bayttan büyükse NASM hata verir.
- Disk okuma hatası mesajı: `DL` (sürücü numarası) korunuyor mu? DAP'ın **offset/segment sırası** doğru mu (offset önce)? Okuma parçaları 64 KiB sınırını geçmiyor mu? INT 13h `AX`/`DX`'i bozduğu için döngü değişkenleri yığında mı?
- Stage 2'ye atladı ama çalışmıyor: sektör sayısı (`STAGE2_SECTORS`) hem Makefile'da hem asm'de aynı mı? `0x7E00` adresine mi yükleniyor, `org 0x7E00` mu?
- Çok az sektör okumak OSDev'e göre en sık bootloader hatalarından biridir (✅ *Beginner Mistakes*): kernel boyutu değiştikçe `KERNEL_SECTORS` otomatik hesaplanmalı (Makefile'da `stat`).

## 5. Gerçek donanım hakkında
Bu proje QEMU'da doğrulandı; **gerçek donanım denenmedi**. Gerçek makinede ek riskler: A20 yöntemi (8042 yoksa), VBE modu (1024×768×32 yok olabilir), BIOS'un `INT 13h` uzantı desteği, E820 liste farklılıkları. Gerçek diske yazma kuralı: `dd` ile USB/diske **Claude yazmaz**; komutu kullanıcıya verir, kullanıcı doğru aygıtı (`lsblk`) kontrol ederek çalıştırır. VirtualBox/VMware (BIOS modu) ara adım olarak denenebilir 📚.

## 6. Triple fault ve ani yeniden başlatma
Belirti: ekran/seri birkaç saniyede bir baştan başlar, ya da QEMU sürekli kapanır-açılır.
```
qemu-system-x86_64 -drive format=raw,file=build/x86_64/os.img -net none \
    -d int,cpu_reset -no-reboot -D qemu.log -display none -serial file:serial.log
```
`qemu.log`'da son kayıtlar (✅ bu projede triple fault bu şekilde incelendi): son istisna vektörü, hata kodu, `RIP`, ardından `CPU Reset`. Yorumlama: önce bir istisna (genelde #GP=13 veya #PF=14), işleyicisi yok/bozuk olduğu için ikinci istisna (#DF=8), onun da işleyicisi yok → triple fault.
Sık nedenler (bu projeden): sayfa tablosunda eşlenmemiş adrese erişim; bozuk GDT (long mode'a geçişte yanlış seçici/`L` biti); IDT boş; kernel'e yanlış adrese atlama; yığın bozuk.
Hangi noktada olduğunu bulmak için §2.3'teki harf noktalarını kullan.

## 7. GDB ile hata ayıklama
Terminal 1:
```
qemu-system-x86_64 -s -S -drive format=raw,file=build/x86_64/os.img -net none -m 256M
```
(`-s` = 1234 numaralı portta gdb sunucusu, `-S` = ilk komuttan önce dur; ✅ QEMU belgesi.)
Terminal 2:
```
gdb build/x86_64/kernel.elf
(gdb) target remote :1234
(gdb) hbreak kernel_main
(gdb) continue
(gdb) info registers rdi          # 0x9000 beklenir
(gdb) x/16gx $rdi                 # boot_info
(gdb) bt
```
**Denenmiş tuzaklar:**
- Önce `target remote`, **sonra** `hbreak` (bağlanmadan donanım kesme noktası "desteklenmiyor" der). Normal `break` yerine `hbreak` kullanılır: yazılım kesme noktası belleğe bir `int3` baytı yazar, ama kernel `0x100000`'a Stage 2 tarafından **sonradan kopyalanır** ve bu bayt ezilebilir (bu bir mantıksal çıkarımdır; aynı sonucu `hbreak` ile aldık). Donanım kesme noktası bellek içeriğine dokunmaz. QEMU TCG'de donanım kesme noktası sayısı pratikte sınırsızdır (✅ QEMU belgesi).
- `set architecture i8086` bu GDB sürümünde **tanınmadı**. Real mode'da (boot sektörü/Stage 2) GDB ile adım atma güvenilir değil; bunun yerine: `hbreak *0x7c00`, `info registers`/`$rip`, `objdump -D -m i8086` ve QEMU monitörü kullan. 16-bit hata ayıklamada seri kontrol noktaları (§2.3) çok daha pratiktir.
- GDB varsayılan olarak **sanal** adres çevirisiyle bellek okur; erken açılışta (sayfalama kurulmadan) fiziksel bellek için `maintenance packet Qqemu.PhyMemMode:1` kullanılabilir (✅ QEMU belgesi). Alternatif: QEMU monitöründe `xp`.
- Tek adımlama (`stepi`) varsayılan olarak IRQ/zamanlayıcıyı kapatır (✅ QEMU belgesi); bu bir kesme hatasını gizleyebilir, Aşama 6 sonrasında bunu bil.
- GDB soketi kimlik doğrulamasızdır (✅ QEMU belgesi): sadece yerel makinede, ağa açma.

## 8. `make test` başarısız olursa
1. `build/x86_64/serial.log` son satır(lar)ı: `selftest` başarısız mı, `panic` mi var?
2. `build/x86_64/monitor.log`: QEMU hata mesajı (örn. imaj bulunamadı, `-accel kvm` izni).
3. `screen.png` oluştuysa aç ve bak; yazı bozuksa font/`fbcon` sorunu, boşsa framebuffer.
4. Zaman aşımı: `TIMEOUT=120 make test` ile uzat; yavaş TCG olabilir. Ama 60 sn'de bir şey görünmüyorsa asıl sorun çoğu zaman boot'tur (§4, §6).
5. WSL2'de KVM: `ls -l /dev/kvm`; yazılamıyorsa `run.sh` TCG'ye düşer (yavaş ama çalışır).

## 8b. Pi (aarch64) ve USB'de yaşanan hatalar (2026-12-06, hepsi çözüldü)
- **Ctrl+C'den sonra klavye susuyor** (iki kez: Pi UART ve USB). Neden: tuş işleyicisi Ctrl+C ile programı durdurur,
  `schedule()` başka göreve geçer ve işleyici **geri dönmez**; ondan sonra gelecek iş (GIC EOI / sonraki USB rapor
  isteği) hiç yapılmaz. Kural: donanımı yeniden kur (EOI, yeni istek) **tuşu teslim etmeden önce**.
  Belirti seri logda: `^C`, `exit code 255`, `>` var, sonraki komutun yankısı yok.
- **"Unknown instruction at PC 0x8000000010"** (aarch64 program). Neden: aarch64 gcc fonksiyonları 32 bayta hizalar,
  16 baytlık başlık ile `_start` arasına dolgu girdi. Düzeltme: `ulib.o` için `-falign-functions=4`.
  Bayrak değişince make nesneleri yeniden derlemez: `rm build/aarch64/user/*.o`. Kontrol: `objdump -d` ile ilk komut.
- **QEMU `raspi4b`'de PL011 hiçbir şey yazmıyor:** CR'de UARTEN/TXE/RXE açılmalı (QEMU 10 bunu denetler).
- **QEMU SD kartı EMMC'de (`0xFE300000`), gerçek Pi 4 EMMC2'de (`0xFE340000`)**: sürücü ikisini de dener.
- **`qemu-aarch64` (kullanıcı modu) kurulu değil**: aarch64 programları ana makinede çalışmaz; `cc` aarch64 çıktısı
  ana makinede yalnızca `aarch64-linux-gnu-objdump -D -b binary -m aarch64` ile incelenir, asıl test OS içinde.
- Gerçek Pi'de ilk açılışta bakılacaklar (QEMU firmware'i çalıştırmadığı için sınanmadı): `config.txt`, GIC'in
  firmware tarafından açık bırakılması (`enable_gic`), UART saati (`init_uart_clock`), EMMC2, dtb dosya adı.
- **Gerçek Pi'de seri port tamamen sessiz** (2026-12-24, 0 bayt, güç verince bile): neden USB-TTL kablolarıydı.
  Önce kanıt: yeşil ışık tek sefer yanıp sönüp kalıyorsa firmware çekirdeği başlatmış demektir (hata deseni sürekli
  tekrarlar). Bağlantı: dönüştürücünün GND → pin 6, RXD → pin 8 (TX), TXD → pin 10 (RX); VCC/5V/RTS/CTS boş.
  Şüphede dönüştürücünün TX'ini RX'ine bağlayıp gönderilen yazının geri geldiğine bak.
- **QEMU `raspi4b`'de PCIe yok:** `0xFD500000`'a erişim "external abort" (ESR 0x96000010). PCIe kodu yalnızca firmware'in
  device tree'si (x0) `brcm,bcm2711-pcie` içeriyorsa çalışır; QEMU -dtb verilse de bu düğümü siler.
- **Kart okuyucu Imager ile yazamadı** ("Error writing", sonra kart bölümsüz/"No Media"); Windows dosya kopyalaması
  çalıştı. Geçici çözüm: kartın FAT32 bölümüne 6 açılış dosyası (`start4.elf fixup4.dat *.dtb config.txt kernel8.img
  loader.img`); çekirdek açılır ama FAT16 bölümleri olmadığından dosya komutları/programlar çalışmaz.

## 9. Hata raporu biçimi (kullanıcıya)
**Belirti** (ne gördün; log/ekran) → **Neden** (kanıtla: hangi komutun çıktısı) → **Düzeltme** (hangi dosya, hangi satır, neden) → **Doğrulama** (hangi test geçti). Kanıtsız "şu olabilir" ile kod değiştirme.
