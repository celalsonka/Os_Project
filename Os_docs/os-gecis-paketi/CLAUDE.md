# CLAUDE.md

**Bitirme projesi:** sıfırdan 64-bit bir işletim sistemi. Asıl amaç işletim sistemi adımlarının ve işleyişinin **anlaşılması**. Kod sade, okunabilir ve açıklanabilir olmalı.

@Sistem_Yapısı.md

## Değişmez kurallar
1. **Dış kütüphane / hazır bootloader yok.** UEFI (gnu-efi, EDK2), GRUB, Limine, Multiboot, libc kullanılmaz; yerine başka bir kütüphane de konmaz. Yalnızca derleyicinin freestanding başlıkları (stdint, stddef, stdarg, stdbool).
2. **Sade kal.** Kod yazmadan önce "bunu yazmadan çözebilir miyim?" diye sor. İstenmeyen özellik, gereksiz soyutlama, "ileride lazım olur" kodu, kullanılmayan fonksiyon ekleme. Kurallar: `docs/06-sadelik-kurallari.md`.
3. **Her aşamada dur.** Aşama bitince: ne yapıldı (öğrenci seviyesinde, 3-6 cümle), nasıl doğrulandı, değişen dosyalar. Kullanıcı onayı olmadan sonraki aşamaya geçme.
4. **Önemli satırlara Türkçe açıklayıcı yorum** ("ne" değil "neden"). Yeni kavram (A20, GDT, PAE, IDT...) ilk geçtiği yerde 1-2 cümleyle açıklanır.
5. **Hata olursa tahminle kod değiştirme.** Önce çıktıyı/logu analiz et, nedenini açıkla, sonra düzelt (`docs/05-hata-ayiklama.md`).
6. **Doğrulamadan "bitti" deme:** `make test` + seri log + `build/x86_64/screen.png`'yi gerçekten açıp bak. Başarısızsa bunu açıkça söyle.
7. Gerçek disk aygıtlarına (`/dev/sd*`, `/dev/nvme*`, SD kart, USB) **asla** yazma. Proje klasörü dışındaki dosyaları değiştirme. Kurulum (sudo) komutlarını kullanıcıya ver.
8. Başkasının kodunu kopyalama: kaynakları oku, anla, **kendi kodunu yaz**. Esinlendiğin kaynağı yorumda ve `docs/03-kaynaklar.md`'de an (lisans, akademik dürüstlük).
9. Emin olmadığın donanım/mimari ayrıntısını uydurma: önce `docs/`, sonra OSDev wiki / Intel SDM; bulamazsan "emin değilim" de.

## Komutlar
`make` · `make run` · `make test` · `make clean` · GDB: `docs/05-hata-ayiklama.md`

## Dokümanlar — ne zaman hangisini oku
| Yaparken | Oku |
|---|---|
| UEFI → BIOS geçişi (aşamalar G0-G5) | `docs/01-gecis-plani.md`, referans: `referans/` |
| Bootloader, boot_info, bellek yerleşimi, long mode | `docs/02-boot-sureci.md` |
| Bir konuyu araştırmak, kaynak/örnek proje bulmak | `docs/03-kaynaklar.md` |
| Yeni özellik/aşama (kesme, bellek, klavye, görev...) | `docs/04-gelistirme-yol-haritasi.md` |
| Hata, çökme, "açılmıyor" | `docs/05-hata-ayiklama.md` |
| Kod yazma/inceleme, kapsam kayması şüphesi | `docs/06-sadelik-kurallari.md` |
| Yeni mimari/araç/yöntem kararı; "başka projeler bunu nasıl yapıyor?" | `docs/07-iyi-projelerden-cikarimlar.md`, `docs/08-yontemler.md` |
| Karar vermek/kaydetmek, aşama notu (tez), test/aşama döngüsü | `docs/09-karar-gunlugu.md`, `docs/08-yontemler.md` |

Oturum başında: `Sistem_Yapısı.md` içindeki **Durum** bölümünden nerede kaldığımızı oku. İş bitince o bölümü güncelle.
Yeni bir özelliğe başlamadan önce `docs/04`'teki ilgili bölümü oku; `docs/` ile çelişen bir ihtiyaç çıkarsa önce kullanıcıya sor, belgeyi sonra güncelle.
`docs/07-09` **geçiş için gerekmez**; proje devam ederken (yeni aşama, mimari karar, tez notu) kullanılır. Önemli kararları `docs/09` günlüğüne, aşama sonunda onaylı aşama notunu `docs/asamalar/` altına yaz.

## Dosya haritası (kısa)
`boot/` yükleyici (NASM) · `include/boot_info.h` sözleşme · `kernel/` ortak kernel · `kernel/lib/` kendi libc'miz · `arch/x86_64/` mimariye özel kod · `build/` çıktılar (git'te yok)
