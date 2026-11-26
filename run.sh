#!/usr/bin/env bash
# run.sh — İşletim sistemini QEMU ile çalıştırır.
#   ./run.sh         pencereli (make run): açılış diski build/os.img + kullanıcı diski kullanici.img
#   ./run.sh --test  başsız (make test): sistemi QEMU monitöründen tuş göndererek uçtan uca
#                    sınar. Kullanıcı diskinin TEMİZ bir kopyasını kullanır (kullanici.img'ye
#                    dokunmaz) ve kalıcılığı sınamak için QEMU'yu iki kez başlatır.
#                    Ekran görüntüleri: build/screen1..5.png
set -euo pipefail
cd "$(dirname "$0")"

BUILD=build
[ -f $BUILD/os.img ] || { echo "Önce 'make' çalıştırın."; exit 1; }

# /dev/kvm yazılabilirse donanım hızlandırma, değilse yazılım emülasyonu (TCG).
if [ -w /dev/kvm ]; then ACCEL=kvm; else ACCEL=tcg; fi

# QEMU varsayılan olarak SeaBIOS ile açılır. Birincil IDE kanalı: index 0 = ana disk
# (açılış), index 1 = yardımcı disk (kullanıcı). -net none: ağdan açılış denemesin.
qemu_args() {
    echo -accel "$ACCEL" -m 256M -net none \
         -drive format=raw,if=ide,index=0,file=$BUILD/os.img \
         -drive format=raw,if=ide,index=1,file="$1"
}

if [ "${1:-}" != "--test" ]; then
    exec qemu-system-x86_64 $(qemu_args kullanici.img) -serial stdio
fi

# ---------------- Başsız test ----------------
DISK=$BUILD/test-disk.img
cp $BUILD/user-empty.img $DISK
rm -f $BUILD/screen*.png $BUILD/serial*.log

# start <oturum>: QEMU'yu başlatır; monitörü (sendkey, screendump, quit) fd 3'ten besleriz.
start() {
    SERIAL=$BUILD/serial$1.log
    rm -f "$SERIAL"         # Eski logdaki "Kernel hazir" yanıltmasın: tuşlar açılışta kaybolur
    exec 3> >(exec qemu-system-x86_64 $(qemu_args $DISK) -display none \
                -serial file:"$SERIAL" -monitor stdio > $BUILD/monitor$1.log 2>&1)
    wait_for "Kernel hazir" 60
}

stop() {
    echo quit >&3
    exec 3>&-
    sleep 2                 # QEMU diski kapatsın
}

screenshot() {
    sleep 1
    echo "screendump $BUILD/screen$1.png -f png" >&3
    sleep 1
}

fail() {
    echo "BAŞARISIZ: $1. Seri log son satırlar:"
    tail -n 15 "$SERIAL" 2>/dev/null || true
    echo quit >&3
    exit 1
}

# wait_for <desen> [saniye]: seri logda satır başında <desen> (grep düzenli ifadesi) görünene kadar bekle.
wait_for() {
    for ((t = 0; t < ${2:-30} * 10; t++)); do
        grep -aq "^$1" "$SERIAL" 2>/dev/null && return 0
        sleep 0.1
    done
    fail "'$1' görülmedi"
}

# keys <ad>...: QEMU tuş adlarıyla bas-bırak. Adlar FİZİKSEL tuşu (ABD düzeni) söyler.
keys() {
    for k in "$@"; do echo "sendkey $k" >&3; sleep 0.12; done
}

# type_text <metin>: metni kernel'in Türkçe Q düzenine göre fiziksel tuşlarla yazar.
type_text() {
    local s=$1 c
    for ((n = 0; n < ${#s}; n++)); do
        c=${s:n:1}
        case $c in
            ' ') keys spc ;;      i) keys apostrophe ;;    ı) keys i ;;
            ğ) keys bracket_left ;; ü) keys bracket_right ;; ş) keys semicolon ;;
            ö) keys comma ;;      ç) keys dot ;;          .) keys slash ;;
            ,) keys backslash ;;  '"') keys grave_accent ;; :) keys shift-slash ;;
            +) keys shift-4 ;;    =) keys shift-0 ;;      '*') keys minus ;;
            -) keys equal ;;      '<') keys less ;;       '>') keys shift-less ;;
            '(') keys shift-8 ;;  ')') keys shift-9 ;;    '&') keys shift-6 ;;
            '!') keys shift-1 ;;  [A-Z]) keys "shift-${c,,}" ;;
            *) keys "$c" ;;
        esac
    done
}

# run <komut> <beklenen>: komutu yaz, Enter'a bas, beklenen satırı bekle.
run() {
    type_text "$1"; keys ret
    wait_for "$2"
}

echo "QEMU başlatıldı (accel=$ACCEL)"
start 1
echo "Açılış tamam: $(grep -a 'selftest' "$SERIAL" | tr -d '\r')"

# 1) Klavye: Türkçe Q, Shift, AltGr+Q = @, Caps Lock (ı->I, i->İ), Backspace
type_text "yaz Merhaba ğüşıöç "
keys shift-bracket_left shift-bracket_right shift-semicolon shift-i shift-apostrophe \
     shift-comma shift-dot spc alt_r-q spc caps_lock i apostrophe caps_lock x backspace ret
wait_for "Merhaba ğüşıöç ĞÜŞIİÖÇ @ Iİ"
echo "1 Klavye tamam"
screenshot 1

# 2) Font değişimi + kaydırma (16x32 font: 64x24 karakter)
run "font terminus32" "Font : terminus32"
run "bellek" "  Kullan.*255 MiB"
run "yardim" "  istisna "
echo "2 Font ve kaydırma tamam"
screenshot 2
run "font terminus16" "Font : terminus16"

# 3) Programlar, görevler, bellek koruması. Görev no'ları: 1 = bosta, sonra sırayla.
run "dosyalar" "  yorumla "
run "merhaba" "Merhaba! Ben kullanıcı modunda"
run "sayac &" "\\[3\\] sayac arka planda"
run "gorevler" "  3 .*sayac"
wait_for "sayac: 5"
run "hata" "Program hatasi: #PF.*adres 0x100000"
wait_for "\\[hata\\] çıkış kodu 255"
echo "3 Programlar, çok görevlilik ve bellek koruması tamam"

# 4) Klavye girdisi (read), Ctrl+C, program başlatan program (spawn/wait)
run "selam" "Adın ne?"
run "Ada" "Merhaba, Ada!"
run "sonsuz" "sonsuz: döngüye giriyorum"
keys ctrl-c
wait_for "\\^C"
run "zaman" "Açılıştan beri"
run "kabukcuk" "kabukcuk: program adı yazın"
run "merhaba" "(çıkış kodu 0)"
run "cik" ""
echo "4 Girdi, Ctrl+C ve spawn/wait tamam"

# 5) Dosya işlemleri ve OS içinde program yazma (editör + yorumlayıcı)
run "yaz deneme > not.txt" ""
run "oku not.txt" "deneme"
run "kopyala not.txt kopya.txt" ""
run "sil not.txt" ""
run "sil merhaba" "Silinemedi: sistem dosyaları silinemez"
run "duzenle deneme.tr" "Yeni dosya: deneme.tr"
run "e" "(bitirmek için"
type_text 'yaz "Toplam: ", 2 + 3'; keys ret
type_text 'eger 2 * 3 >= 6 ise'; keys ret
type_text 'yaz "koşul doğru"'; keys ret
type_text 'son'; keys ret
run "." ""
run "k" "Kaydedildi"
run "c" ""
run "deneme.tr" "Toplam: 5"
wait_for "koşul doğru"
run "topla.tr" "Birinci sayı:"
run "12" "İkinci sayı:"
run "30" "Toplam: 42"
run "dosyalar" "  kopya.txt "
echo "5 Dosyalar, editör ve yorumlayıcı tamam"
screenshot 3
stop

# 6) Kalıcılık: disk ana makinede okunur, sonra QEMU yeniden başlatılır
$BUILD/fsutil oku $DISK deneme.tr | grep -q 'yaz "Toplam: ", 2 + 3' \
    || { echo "BAŞARISIZ: deneme.tr ana makinede okunamadı"; exit 1; }
start 2
run "dosyalar" "  deneme.tr "
run "deneme.tr" "Toplam: 5"
echo "6 Kalıcılık tamam: dosya yeniden başlatmadan sonra duruyor ve çalışıyor"
screenshot 4

# 7) Çekirdek istisnası: sıfıra bölme -> yazmaç dökümü ve panic (sistem durur)
run "istisna" "ISTISNA: #DE Sifira bolme"
wait_for "PANIC: cekirdekte islemci istisnasi"
echo "7 İstisna işleyicisi tamam"
screenshot 5
stop
echo "BAŞARILI. Ekran görüntüleri: $BUILD/screen1..5.png"
