# PROMPT.md — Claude Code'a verilecek istemler

Önce paketin içeriğini **proje köküne** kopyala (eski `CLAUDE.md` ve `Sistem_Yapısı.md` üzerine yazılır; istersen önce `git commit` ile yedekle).
Sonra proje klasöründe Claude Code'u aç ve **İstem 1**'i yapıştır.

---

## İstem 1 — UEFI → BIOS geçişi

```
Bu bir işletim sistemi bitirme projesi. Önce şu dosyaları sırayla oku: CLAUDE.md, Sistem_Yapısı.md,
docs/01-gecis-plani.md, docs/02-boot-sureci.md, docs/06-sadelik-kurallari.md.

GÖREV
UEFI/gnu-efi tabanlı önyüklemeyi tamamen kaldır; yerine başka hiçbir kütüphane/bootloader koyma
(GRUB, Limine, Multiboot, EDK2 yok). Yeni yol: eski BIOS + kendi yazdığımız iki aşamalı NASM yükleyicisi
(stage1: boot sektörü, stage2: real → protected → long mode) ve düz binary kernel. 64-bit kernel ve
kernel'in ortak kodu (kernel/, kernel/lib/) korunur. Ayrıntı ve aşamalar docs/01'de (G0–G5).

NASIL ÇALIŞ
- Aşamaları docs/01'deki sırayla yap (G0 → G5). Her aşamanın sonunda DUR: ne yaptığını öğrenci
  seviyesinde 3-6 cümleyle anlat (hangi işletim sistemi kavramı, neden böyle), doğrulama çıktısını göster,
  değişen dosyaları listele ve ONAYIMI bekle. Onay almadan sonraki aşamaya geçme.
- referans/ klasörü test edilmiş bir uygulamadır. Onu topluca kopyalama: aşamanın kavramını anlat,
  kodu aşama aşama kendin yaz/ekle, sonra `diff -u` ile referansla karşılaştır. Ortamım farklı
  (WSL2, gcc 15.2, nasm 3.01, QEMU 10.2.1); referanstan farklı sonuç çıkarsa nedenini araştır.
- Her aşamanın doğrulaması docs/01'de yazılı. "Bitti" demeden önce çalıştır: `make test`, seri log ve
  build/x86_64/screen.png'yi AÇIP BAK. Başarısız olanı başarılıymış gibi sunma; denemediğini "denenmedi" yaz.
- Hata olursa tahminle kod değiştirme: önce çıktıyı/logu analiz et (docs/05), nedenini açıkla, sonra düzelt.
- Eski UEFI yolu G4'e kadar çalışır kalsın; boot/uefi/ yalnızca G5'te silinir. Başlamadan `git tag uefi-son`
  ve `git checkout -b bios-gecis` yap. Birleştirmeyi (merge) bana sormadan yapma.
- Sadelik: dış bağımlılık yok, istenmeyen özellik yok, gereksiz soyutlama yok. Önemli satırlara Türkçe
  "neden" yorumu; ilk geçen kavramı (A20, GDT, PAE, E820...) 1-2 cümleyle açıkla.
- Gerçek disk aygıtlarına (/dev/sd*, /dev/nvme*, USB, SD) asla yazma; proje klasörü dışını değiştirme;
  eksik paket olursa sudo komutunu bana ver (sudo şifresi girilemez).
- Araştırma gerekirse docs/03-kaynaklar.md'deki ✅ kaynaklara önce bak; ⚠️ işaretlilerin içeriğini
  doğrulamadan kullanma; kaynağı yorumda an; başkasının kodunu kopyalama.

BAŞLA
Önce 5-6 satırda planı özetle ve tek bir şeyi sor: "UEFI desteğini ikinci seçenek olarak tutmayacağız,
doğru mu?" Cevabımı bekle, sonra G0'ı yap ve G0 sonunda dur.
```

---

## İstem 2 — Yeni özellik / sonraki aşama (geçişten sonra tekrar tekrar kullan)

```
CLAUDE.md ve Sistem_Yapısı.md'deki "Durum" bölümünü oku, nerede kaldığımızı söyle.
Bu oturumun görevi: <Aşama 5 — GDT, IDT ve istisnalar | veya kendi özelliğin>.

1. docs/04-gelistirme-yol-haritasi.md'deki ilgili aşamayı, docs/06-sadelik-kurallari.md'yi ve
   (gerekirse) docs/03-kaynaklar.md'deki ✅ kaynakları oku. OSDev/Intel SDM'de doğrulayamadığın bir
   ayrıntıyı uydurma; "emin değilim, şunu kontrol edelim" de.
2. Kod yazmadan önce: kapsamı, "bu aşamada YAPILMAYACAKLAR" listesini, yeni dosyaların adlarını ve
   tek cümlelik amaçlarını 8-10 satırda yaz; onayımı bekle.
3. Küçük adımlarla ilerle; her adımdan sonra `make test` geçsin. Mimariye özel kod arch/x86_64/ altında,
   ortak kod kernel/ altında kalsın. Mantık testlerini kernel/selftest.c'ye ekle.
4. Bitince: öğrenci seviyesinde özet, doğrulama çıktısı (screen.png'yi açıp bakarak), değişen dosyalar,
   satır sayısı değişimi (`wc -l`). Sistem_Yapısı.md'deki Durum kutusunu işaretle. DUR ve onayımı bekle.
```

---

## İstem 3 — Oturum kesildi / yeni oturumda devam

```
CLAUDE.md ve Sistem_Yapısı.md'nin "Durum" bölümünü oku, `git log --oneline -10` ve `git status` bak.
Son tamamlanan aşamayı, yarım kalan işi ve sıradaki adımı 5 satırda özetle. Ben onaylayana kadar kod yazma.
```

---

## İstem 4 — Hata ayıklama

```
<belirti: ne yaptım, ne gördüm; log/ekran görüntüsü>
docs/05-hata-ayiklama.md'yi oku. Tahminle kod değiştirme: önce kanıt topla (seri log, QEMU monitörü,
gerekirse GDB/-d int), nedenin ne olduğunu kanıtıyla açıkla, çözümü önermeden önce bana söyle.
Onayımdan sonra düzelt ve aynı testle doğrula.
```

---

## İstem 5 — Aşama sonu: aşama notu ve karar günlüğü (tez için)

```
Aşama <n> onaylandı. docs/09-karar-gunlugu.md'deki şablonla (1) bu aşamada verdiğimiz kararları
karar günlüğüne ekle (durumları "Önerildi" bırak, onayımı bekle) ve (2) docs/asamalar/<NN>-<ad>.md aşama
notunu yaz. Yalnızca doğruladığın şeyleri "çalışıyor" diye yaz; gerçek log/komut çıktılarını kullan;
denemediğini "denenmedi" olarak işaretle. Kaynakları docs/03'teki bağlantılarla an. Sonra Sistem_Yapısı.md
Durum kutusunu güncelle ve dur.
```

## İstem 6 — Büyük bir mimari/yöntem kararı için araştırma

```
Karar sorusu: <örn. "Aşama 8'de çekirdeği üst yarıya taşıyalım mı?">
docs/07, docs/08 §8 ve docs/03'ü oku. En az iki seçeneği, ilgili kaynak sayfalarını gerçekten açarak
karşılaştır (anlaşılırlık, kod bütçesi, doğrulanabilirlik, geri dönüş maliyeti). Açamadığın sayfayı
söyle, içeriğini tahmin etme. Bir tablo ve öneri çıkar, kodlamadan önce bana sor; kararı
docs/09'a "Önerildi" olarak ekle.
```

---

## Kullanım notları (kullanıcı için)
- Başka bir yerden yapıştırırsan `<...>` kısımlarını doldur.
- Claude'un bağlamı dolarsa yeni oturumda **İstem 3**'ü kullan; durum `Sistem_Yapısı.md` içinde tutulur.
- `CLAUDE.md` ve `Sistem_Yapısı.md` her oturumda otomatik yüklenir (~155 satır, Claude Code belgesinin önerdiği ~200 satır sınırının altında); `docs/` ise gerektiğinde okunur, bu yüzden bağlamı şişirmez.
- `docs/07-09` geçiş için gerekmez; proje devam ederken (yeni aşama, mimari karar, tez notları) kullanılır. İstem 5 ve 6 bu belgeleri devreye sokar.
- Kural değiştirmek istersen `CLAUDE.md`'yi düzenle; kurallar orada tek yerde.
