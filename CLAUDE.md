# CLAUDE.md

**Bitirme projesi:** sıfırdan, hiçbir hazır kütüphane/bootloader kullanmadan yazılan 64-bit bir işletim sistemi.
Asıl amaç işletim sisteminin adımlarının ve işleyişinin **anlaşılması**. Kod sade, okunabilir ve tek oturuşta anlatılabilir olmalı.

@Sistem_Yapısı.md

## Değişmez kurallar
1. **Dış kütüphane / hazır bootloader yok.** UEFI (gnu-efi, EDK2), GRUB, Limine, Multiboot, libc kullanılmaz; yerlerine başka bir kütüphane de konmaz. Yalnızca derleyicinin freestanding başlıkları (`stdint.h`, `stddef.h`, `stdarg.h`, `stdbool.h`).
2. **Sade kal, boilerplate yazma.** Kod yazmadan önce sor: "İstenen bu mu? Yazmadan çözülür mü? İkinci bir kullanıcısı var mı?" İstenmeyen özellik, "ileride lazım olur" kodu, tek kullanıcılı soyutlama, kullanılmayan fonksiyon, savunmacı yığınlar yok. Ayrıntı: `Os_docs/os-gecis-paketi/docs/06-sadelik-kurallari.md`.
3. **Küçük adım, her adım çalışır.** Bir aşama birkaç küçük adıma bölünür; her adımdan sonra `make test` geçer. Önce kavramı anlat, sonra kodu yaz.
4. **Her aşamada dur.** Aşama bitince: ne yapıldı (öğrenci seviyesinde 3-6 cümle, hangi kavram ve neden), nasıl doğrulandı, değişen dosyalar ve satır sayısı (`wc -l`). Kullanıcı onayı olmadan sonraki aşamaya geçme.
5. **OS'in her parçası İngilizce** (kod, yorumlar, ekran mesajları, komutlar, program adları); bu belgeler ve kullanıcıyla konuşma Türkçe. Yorumlar *neden* der: dosya başında 2-5 satırlık amaç, önemli satırlarda gerekçe. Yeni kavram (A20, GDT, PAE, IDT...) ilk geçtiği yerde 1-2 cümleyle açıklanır. Asm yordamlarında: in / out / clobbers.
6. **Sihirli sayı yok.** Her donanım sabiti adlandırılır (`equ` / `#define`) ve kaynağı yorumda yazar (`; Source: OSDev "A20 Line"`).
7. **Tahminle düzeltme yok.** Hata olursa önce kanıt topla (seri log, QEMU monitörü, `-d int,cpu_reset`, GDB), nedenini açıkla, sonra düzelt (`Os_docs/os-gecis-paketi/docs/05-hata-ayiklama.md`).
8. **Doğrulamadan "bitti" deme.** `make test` + seri log + `build/<arch>/screen*.png`'yi gerçekten açıp bak. Denenmeyeni "denenmedi" diye yaz; başarısızsa açıkça söyle.
9. **Emin olmadığın donanım ayrıntısını uydurma.** Önce `Os_docs` belgeleri, sonra OSDev wiki / Intel SDM; bulamazsan "emin değilim" de.
10. **Başkasının kodunu kopyalama.** `Os_docs/os-gecis-paketi/referans/` dahil: oku, anla, kendi kodunu yaz; sonra `diff` ile karşılaştır. Esinlenilen kaynağı yorumda an.
11. Gerçek disk aygıtlarına (`/dev/sd*`, `/dev/nvme*`, USB, SD kart) **asla** yazma. Proje klasörü dışını değiştirme. `sudo` şifresi girilemez: kurulum komutunu kullanıcıya ver.
12. Kapsam koruması: yalnızca istenen aşamanın işi; ilgisiz yeniden düzenleme/biçim değişikliği yok. Yeni dosya eklemeden önce adını ve tek cümlelik amacını kullanıcıya söyle.

## Komutlar
`make [ARCH=aarch64]` (derle; varsayılan x86_64) · `make [ARCH=aarch64] run` (pencereli QEMU) · `make test` (önce `make test-cc`: derleyici testleri ana makinede; sonra **her iki mimaride** QEMU'da uçtan uca test, ekran görüntüleri) · `make clean` · `make reset-disk` (kalıcı kullanıcı diskini `user.img` ilk haline döndürür) · `USB=1 make run` (x86, yalnızca USB klavye) · `make ARCH=aarch64 sdcard` (gerçek Pi için kart imajı; karta kullanıcı yazar) · `make ARCH=aarch64 send DEV=/dev/ttyUSB0` (zincirleme yükleyiciye çekirdek gönder)
Gerekenler: `gcc binutils nasm make qemu-system-x86 dosfstools mtools console-setup-linux gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu qemu-system-arm`

## Belgeler (`Os_docs/os-gecis-paketi/docs/`)
Bu belgeler eski UEFI kodundan **geçiş** için yazıldı; teknik içerikleri (boot süreci, tuzaklar, kaynaklar) geçerli,
ama "mevcut kernel kodu korunur / selftest 85/85" gibi eski koda dayanan ifadeler artık geçersiz.
**Çelişki olursa bu dosya ve `Sistem_Yapısı.md` geçerlidir.**

| Yaparken | Oku |
|---|---|
| Boot sektörü, stage 2, A20/E820/VBE, long mode, `boot_info` | `02-boot-sureci.md` (+ `01-gecis-plani.md` G1-G4 doğrulama adımları) |
| Kernel aşamaları (kesme, bellek, klavye, görev...) | `04-gelistirme-yol-haritasi.md` (aşama numaraları `Sistem_Yapısı.md`'dekiyle değil, konuyla eşleşir) |
| Kaynak / örnek proje aramak | `03-kaynaklar.md` (✅ olanlara önce bak, ⚠️ olanları doğrulamadan kullanma) |
| Hata, çökme, "açılmıyor", GDB | `05-hata-ayiklama.md` |
| Kod yazma/inceleme, kapsam şüphesi | `06-sadelik-kurallari.md` |
| Mimari/yöntem kararı, karar günlüğü, aşama notu (tez) | `07`, `08`, `09` |
| Takılınca karşılaştırma | `../referans/` (test edilmiş stage1/stage2/Makefile; kopyalama) |
| "Daha önce ne yaptık?" / iş paketi bitti | `10-gelistirme-gunlugu.md` (en yeni üstte; paket bitince girdi ekle, kodla aynı commit) |
| "X kimi çağırıyor, nerede?" (kod grafı) | `graphify explain "task_block"` · `graphify path "A" "B"` · `graphify query "..."`; çıktı `graphify-out/` (git'e girmez), C dosyaları için `graphify update .` (LLM yok, ücretsiz); asm/.S/.ld graf dışında |

Oturum başında `Sistem_Yapısı.md` → **Durum** bölümünden nerede kaldığımızı oku; iş bitince o bölümü güncelle.
