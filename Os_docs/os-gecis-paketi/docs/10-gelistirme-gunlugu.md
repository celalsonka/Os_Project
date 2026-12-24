# 10 — Geliştirme günlüğü

> Her iş paketi bitince **bir girdi** eklenir (en üste, en yeni önce). Amaç: yeni bir oturumda (ya da tez yazarken)
> "ne zaman, ne yaptık, neyi öğrendik" sorusunun tek yerden cevaplanması. Ayrıntı buraya değil, ilgili belgeye:
> mimari → `Sistem_Yapısı.md`, karar → `09`, hata dersi → `05`. Girdi kısa tutulur (3-6 satır).
> Claude Code'daki Stop hook'u (`.claude/hooks/log-reminder.sh`) bu dosyada yer almayan yeni commit görürse hatırlatır:
> günlük girdisini kodla **aynı commit'e** koy.

Biçim:
```
## YYYY-AA-GG — <başlık>  (commit'ler / PR)
- Yapılan: ...
- Doğrulama: make test / gerçek donanım / denenmedi ...
- Öğrenilen / dikkat: ...
- Açık kalan: ...
```

## 2026-12-24 — Kelime işlemci `word`  (bu commit)
- Yapılan: `user/word/` (6 dosya): A4 sayfa görünümü, biçimlendirme, seçim, pano, geri al/yinele, bul, RTF ve düz
  metin. Çekirdek: `read_key` (15), ok/Home/End/Page/Delete tuşları (PS/2, USB, seri kaçış dizileri), USB tuş tekrarı.
- Doğrulama: `make test` iki mimaride (5b, x86'da ayrıca USB klavyeyle 6b2). Ana makinede ASan ile rastgele işlem, RTF
  gidiş-dönüş ve 20.000 bozuk RTF denemesi (kalıcı test değil). Kaydedilen RTF'i .NET RichTextBox doğru okudu.
- Öğrenilen / dikkat: Terminus'un 28'lik "kalın" fontu normaliyle aynı çizgi kalınlığında → kalın, 1 piksel kaydırıp iki
  kez çizilerek üretiliyor. Ctrl+I = Tab, Ctrl+H = Backspace, Ctrl+J/M = Enter: kısayol olamaz.
- Açık kalan: gerçek Pi'de denenmedi; Microsoft Word'ün kendisinde açılmadı; resim, tablo, iki yana yaslama yok.

## 2026-12-24 — Pi 4'te USB klavye: PCIe + VL805, DMA belleği, hub  (2976874 + bu commit)
- Yapılan: `arch/aarch64/pci.c` (BCM2711 PCIe: sıfırlama, bağlantı, giriş/çıkış pencereleri, bus 1'e köprü; mailbox ile
  VL805 programı); `arch.h`: `arch_pci_*` → `arch_xhci_base`, `MAP_DMA`, `arch_dma_barrier`; `usb.c`: tek seviye hub
  (route string, TT), aygıt başına kontrol halkası, tam hızda ep0 paket boyu; `usb_init` artık kesmeler açıldıktan sonra.
  PCIe yalnızca device tree'de `brcm,bcm2711-pcie` varsa (yükleyici x0'ı artık çekirdeğe aktarıyor).
- Doğrulama: `make test` iki mimaride (x86 6b: klavye QEMU `usb-hub` arkasında). **Gerçek Pi 4**: PCIe bağlantısı,
  xHCI 1.0, kart üzerindeki 4 portlu hub, düşük hızlı klavye "port 1.1"; PuTTY'de Türkçe harfler, Caps Lock, uptime doğru.
- Dikkat: seri sessizliğin nedeni kablolardı (önce dönüştürücüyü/kabloları sına). Kart okuyucu Imager'la yazamadı; kart
  FAT32'ye elle 6 açılış dosyası kopyalanarak açıldı (çekirdek FAT16 bulamayınca devam eder, `ls` çalışmaz).
- Sonra kart balenaEtcher ile tam imajla (`sdcard.img`, temiz çekirdek) yazıldı: USB klavyeyle `ls` (iki FAT16 bölüm) ve
  `hello` (kullanıcı modu) gerçek Pi'de çalıştı.
- Açık kalan: VL805 firmware sürümü bildirimden sonra da 0 okunuyor (klavye yine çalışıyor); HDMI gözle görülmedi;
  hub arkasında hub aranmaz.

## 2026-12-17 — DOOM sanal makinede çalışıyor  (doom dalı)
- Yapılan: yeni sistem çağrıları `draw` (11), `file_size`/`file_read_at` (12-13, 4. argüman R10/X3), `key_event` (14);
  program sınırı 8 → 32 MiB; FAT okuma istenen bayttan; PS/2 ve USB sürücüleri basma/bırakma olayı verir (`tty.c`
  olay kuyruğu). DOOM (doomgeneric, GPL) `user/doom/`'a kopyalandı, `port/` bizim: küçük libc + platform kodu.
  Deneme programları `colors`, `bigprog`.
- Doğrulama: `make test` iki mimaride (6c: sanal PC'de USB klavyeyle menüden çıkış, sanal Pi'de demo + Ctrl+C);
  `-timedemo demo1` sanal PC'de (KVM) 1466 fps; elle: yürüme, ateş (mermi azalıyor), silah değiştirme.
- Öğrenilen / dikkat: programlarda float yok → DOOM'un 4 dosyasında `OS port:` değişikliği; doomgeneric ayar
  dosyası kaydetmeyi kendisi kapatmış; Makefile'da `:=` sırası (değişken kullanılmadan önce tanımlanmalı).
- İnceleme (bağımsız gözden geçirme) düzeltmeleri: kullanıcı adres denetiminde `addr + len` taşması (eskiden beri
  vardı; program çekirdeği çökertebiliyordu); çağrı sınırı 64 → 256 KiB (64 KiB'tan büyük kayıt yazılamıyor, DOOM
  eski kaydı yine de siliyordu); libc'de `sscanf`, `malloc` taşması, `printf` eksi genişlik.
- Açık kalan: gerçek Pi'de DOOM için Pi USB klavye (2026-12-24'te yapıldı, birleştirildi); ses yok.

## 2026-12-17 — Proje hafızası: geliştirme günlüğü + Stop hook
- Yapılan: bu günlük; geçmiş commit'lerden geriye dönük girdiler; `.claude/settings.json` Stop hook'u
  (günlüğe girmemiş commit varsa oturum sonunda Claude'a hatırlatır); Graphify kod grafı (`pipx install graphifyy`, çıktı `graphify-out/`, eski `referans/` kodu `.graphifyignore` ile dışarıda).
- Doğrulama: hook betiği elle çalıştırıldı (günlük güncelken sessiz, yeni commit varken uyarı).
- Not: OS koduna dokunulmadı.

## 2026-12-12 — Gerçek Raspberry Pi 4: ilk açılış ve SD düzeltmeleri  (17bca9e, 308e492, d8c3ad3 · PR #1-#3)
- Yapılan: Pi 4 taşıması master'a birleşti (PR #1). Gerçek Pi'de firmware → çekirdek → komut satırı (seri), bellek,
  EMMC2 SD kart, programlar, OS içinde `cc`, zincirleme yükleyici çalıştı.
- Hata 1: SD okumada CRC hataları → veri saati 25 → 12,5 MHz, hatada CMD13 + 10 ms + yeniden deneme (PR #2).
- Hata 2: yavaş bir yazma zaman aşımına düştü → bekleme döngüleri yazmaç okuma sayısı yerine süreye (1 s) bağlandı (PR #3).
- Açık kalan: karttaki çekirdek PR #3'ün "DIAG" sürümü (temiz `kernel8.img` karta kopyalanmalı); yavaş yazmanın
  gerçek süresi ölçülmedi; Pi'de USB klavye (PCIe + VL805) ve HDMI'yi gözle doğrulama.

## 2026-12-06 — Raspberry Pi 4 taşıması (QEMU raspi4b) + USB klavye  (21143a0 … ec5ba8a)
- Yapılan: `ARCH` altyapısı; aarch64 açılışı + PL011; istisnalar, GIC-400, generic timer; mailbox → `boot_info`, HDMI;
  MMU, görevler, EL0; SD kart + FAT, seri klavye; UART zincirleme yükleyici; `cc` aarch64 arka ucu;
  x86'da xHCI + USB HID klavye (ortak kod). Kararlar K18-K22 (`09`), hata dersleri `05` §8b.
- Doğrulama: `make test` iki mimaride geçti, ekran görüntüleri kontrol edildi.
- Ayrıca: kullanıcı Makefile ve açılış kodunu kendi yorumlarıyla çalıştı, yorum hataları düzeltildi (0dcd5fc).

## 2026-11-26 — Sıfırdan yeniden başlangıç: BIOS ile açılan sistem  (043230c … ae53af1)
- Yapılan: UEFI sürümü kaldırıldı (`uefi-son` etiketi). Kendi iki aşamalı yükleyicimiz; kesmeler, bellek, görevler,
  kullanıcı modu, sistem çağrıları, klavye/tty, spawn/wait, ATA + FAT16, editör, OS içinde C derleyicisi (`cc`);
  OS tamamen İngilizce. Kararlar K1-K16.
- Doğrulama: `make test` (QEMU, seri log + ekran görüntüleri).

## 2026-10-28 … 10-31 — İlk sürüm (UEFI / gnu-efi)  (850253e … 9680953)
- Yapılan: UEFI yükleyici, bellek haritası, GOP framebuffer, kernel'e devir, metin konsolu.
- Sonuç: kütüphane bağımlılığı ve karmaşıklık nedeniyle bırakıldı (K1).
