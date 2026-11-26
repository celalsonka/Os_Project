# 06 — Sadelik ve anlaşılırlık kuralları

Bu proje bir **bitirme projesi**: işletim sistemi adımlarının ve işleyişinin *anlaşılması* kodun "tam" olmasından önemlidir.
Kullanıcının isteği: "sistem sade anlaşılır olmalı, gereksiz kod yığınlarında boğulmamalı." Bu belge o isteği ölçülebilir kurallara çevirir.
Claude her kod yazmadan/incelemeden önce bunu uygular.

## 1. Tek cümlelik ilke
> Bir öğrencinin, hocasına **tek oturuşta** anlatabileceği en küçük doğru çözüm.

Doğruluktan ödün verme (özellikle donanım ve bellek konusunda); ama doğru olan **en kısa ve en açık** çözümü seç.

## 2. Kod yazmadan önce 5 soru
1. **İstenen bu mu?** Kullanıcının istemediği özellik, "ileride lazım olur" kodu, desteklenmeyen donanım için yer tutucu ekleme.
2. **Hiç yazmadan çözülür mü?** Var olan fonksiyon, bir `memcpy`, bir `kprintf` satırı yeterli mi?
3. **Bir öğrenci okuyup anlar mı?** Anlamak için üç dosya arasında gezmek gerekiyorsa yapı fazla karmaşıktır.
4. **Bu soyutlamanın ikinci bir kullanıcısı var mı?** Yoksa soyutlama yazma (arayüz, function pointer tablosu, "yönetici sınıfı").
5. **Aynı işi yapan kod zaten var mı?** Varsa onu kullan / yeniden düzenle; ikincisini yazma.

Beşinden biri "hayır" diyorsa kodu yazma; kullanıcıya sor.

Başka projelerden (SerenityOS stil belgesi, Oberon'un sadelik hedefi) alınabilecek ek öneriler `docs/08` §6'dadır; kullanıcı onaylarsa bu belgeye taşınır.

## 3. Somut kurallar

**Yapı**
- Bir dosya **tek bir işi** yapar ve adı onu söyler (`fbcon.c` = ekran konsolu). Tipik boyut: 50-250 satır; 400'ü aşarsa bölmeyi düşün, ama bölmek için bölme.
- Şu an kernel+arch toplamı ≈1590 satır (yorumlar dahil). Büyüme **bilinçli** olsun; aşama sonunda satır sayısı raporlanır (`wc -l`).
- Dış bağımlılık yok (`CLAUDE.md` kural 1). Üçüncü taraf kod/kütüphane **eklenmez**; yeni bir yardımcı gerekirse kendi 20 satırını yaz.
- Global durum az ve görünür: `static` olmayan her global bir başlıkta belgelenmiş olmalı.

**Kod**
- Fonksiyon bir ekrana sığar (~40 satır). Dallanma derinliği ≤ 3. İsimler ne yaptığını söyler (`pmm_alloc_page`, `a` değil).
- Makro yerine `static inline` ya da `const`; "akıllı" bit oyunları yerine okunabilir adımlar. Sihirli sayıların hepsi **adlandırılmış sabit** (`#define PIT_BASE_HZ 1193182`, `equ` ile asm'de) ve nereden geldiği yorumda (`; Kaynak: OSDev "PIT"`).
- Hata durumunda ya açıkça `panic("neden")` ya da hata kodu döndür; sessizce yutma.
- `kassert` ile varsayımları kodla (`kernel/panic.c`): kendi kendini belgeler.
- UEFI/GRUB/Multiboot ya da başka bir dış bootloader için "ileride uyumluluk" kodu yazma.

**Yorum (bu projede zorunlu ve Türkçe)**
- Dosya başında 3-6 satır: bu dosya **ne** işe yarar, kernel'in neresine oturur.
- Önemli satırların üstünde **neden**: "ne yapıyor" kodun kendisinden okunur. Kötü: `; ax = 0`. İyi: `; Segmentleri sıfırla: BIOS'un bıraktığı rastgele DS/ES'e güvenilmez`.
- İlk geçen kavram 1-2 cümleyle açıklanır (A20, GDT, PAE, IDT, EOI...). Aynı kavram sonra tekrar açıklanmaz; ilk yere işaret edilir.
- Assembly yordamlarının başında: **ne yapar / girdi / çıktı / bozulan yazmaçlar**.
- Yorum koddan eskiyorsa **yorumu da güncelle**; kod ile çelişen yorum, yorum olmamasından kötüdür.
- Başkasının fikrinden yararlandıysan tek satırla kaynak: `; Kaynak: OSDev "A20 Line"`.

**Derleme**
- Makefile kısa ve düz: kural başına bir iş. Şimdi 65 yorumsuz satır (UEFI'de 83); bu sayıyı gereksiz yere artırma.
- Derleme çıktısı `build/<mimari>/` altında; kaynak ağacını kirletme.
- Uyarılar hata gibi ele alınır (`-Wall -Wextra`); yeni uyarı bırakma.

## 4. Bootloader'a özel
- Her aşamanın görevi tek cümleyle başta yazılı (`docs/02` §6/§7'deki gibi). Stage 1: "diskten oku, atla". Stage 2: "bilgi topla, 64-bit moda geç, kernel'e devret".
- **BIOS'un bize verdiği şeyi dönüştürme:** E820 girdisi doğrudan `boot_info`'ya yazılır. Dönüştürme/sıralama/birleştirme **C'de, kernel'de** yapılır.
- Her asm yordamı tek iş yapar; `check_cpu`, `enable_a20`, `detect_memory`, `set_video_mode` gibi **adı görevini söyleyen** adımlar.
- Seri port kontrol noktaları (`docs/05` §2.3) geliştirme sırasında yardımcıdır; **doğrulama bitince kaldır** (kalıcı olmaları gürültüdür).
- **Bilinçli sadeleştirmeler** (kod yazılmadı; eksik olduğunu bilerek): A20 için 8042 yöntemi, `INT 13h` uzantı yoklaması, CPUID varlık testi, 128'den fazla E820 girdisi, 32 bpp olmayan modlar. Gerçek donanımda sorun çıkarsa **ilk** bunlar eklenir (`docs/02`, `docs/05` §5).

## 5. Yapay zekâ (Claude) için kapsam koruması
- Kullanıcı bir **aşama** istediyse yalnızca o aşamanın "yapılacaklar" listesini yap; "yapma" listesindekileri (docs/04) ekleme.
- "Şunu da düzeltmiş olayım" yok: ilgisiz yeniden düzenleme, biçim değişikliği, yeniden adlandırma yok. Fark (`git diff`) yalnızca isteğin gerektirdiği satırlardan oluşsun.
- Yeni bir dosya/modül eklemeden önce **kullanıcıya adını ve tek cümlelik amacını söyle**.
- Bir özellik gerçekten gerekli ama büyükse (bir sürücü, bir dosya sistemi), önce **en küçük çalışan sürüm** (örn. salt-okunur, tek disk, tek modül) ve onay; sonra genişlet.
- Bir hatayı çözmek için mevcut tasarımı bozacak "geçici yama" ekleme; asıl nedeni bul (`docs/05`).
- Sonuç raporunda yalnızca doğrulanmış olanı "çalışıyor" diye yaz; test edilmeyen için "denenmedi" de.
- **Başkasının kodunu yapıştırma.** Okuyup anladıktan sonra kendi kodunu yaz (öğrenme amacı + lisans: toy_x64_bootloader GPL-3, Osdev-Notes CC BY-NC).

## 6. Dürüst ölçüt: sade ne demektir, ne değildir
- UEFI → BIOS geçişinde yükleyici kod satırı **neredeyse aynı kaldı**: ≈385 → ≈374 yorumsuz satır (ölçüm komutu aşağıda; yaklaşık bir sayımdır). Kazanç **satır sayısında değil**: dış kütüphane, PE/COFF dönüşümü, ayrı firmware (OVMF), Microsoft çağrı kuralı tuzakları ve ELF ayrıştırıcı **kalktı**; her adım kodda **görünür**.
- "Sade" ≠ "az özellik": gerekli doğrulamalar (CPU kontrolü, A20 testi, disk hatası mesajı) kalır; atılan şey gereksiz **soyutlama ve ihtimal**.
- "Sade" ≠ "yorumsuz": bu projede yorum ürünün bir parçasıdır (bitirme jürisi okuyacak).
- Sade ≠ "kısa uğruna anlaşılmaz": tek satıra sığdırılmış hileli ifadeyi açık üç satırla değiştir.

**Ölçüm komutu** (yaklaşık; boş satırları ve yalnızca yorum olan satırları saymaz):
```
# C:        grep -vE '^\s*$|^\s*(//|/\*|\*)' dosya.c | wc -l
# Assembly: grep -vE '^\s*$|^\s*;'            dosya.asm | wc -l
# Makefile: grep -vE '^\s*$|^\s*#'            Makefile | wc -l
```
Referans ölçüm (2026-11-26): UEFI yükleyici `main.c`+`elf.h` = 385; yeni `stage1.asm`+`stage2.asm` = 374; Makefile 83 → 65; kernel+arch toplamı (yorum dahil, `wc -l`) ≈ 1586.

## 7. Aşama sonu kontrol listesi (Claude kendine sorar)
- [ ] `make clean && make test` geçti; `screen.png` açılıp bakıldı.
- [ ] Yeni kod yalnızca bu aşamanın kapsamında; `git diff --stat` beklenen dosyaları gösteriyor.
- [ ] Yeni dosyaların başında amaç yorumu var; önemli satırlarda Türkçe "neden" yorumu var; yeni kavramlar açıklanmış.
- [ ] Kullanılmayan fonksiyon/değişken/dosya yok; ölü kod silindi (geçici debug dahil).
- [ ] Sihirli sayı kalmadı; kaynak yorumda.
- [ ] Mimariye özel kod `arch/x86_64/` altında; ortak kernel `arch.h` arayüzünün ötesine geçmedi.
- [ ] `Sistem_Yapısı.md` Durum kutusu ve (değiştiyse) ilgili `docs/` güncellendi.
- [ ] Satır sayısı değişimi raporlandı (`wc -l`); büyümenin nedeni açık.
- [ ] Kullanıcıya öğrenci seviyesinde özet verildi ve onay beklendi.
