#!/usr/bin/env bash
# run.sh — build/os.img'yi QEMU ile çalıştırır.
#   ./run.sh         pencereli (make run); seri çıktı bu terminale gelir
#   ./run.sh --test  başsız (make test): açılışı bekler, QEMU monitöründen tuş gönderip
#                    klavye/komut satırı/font değişimini sınar, ekran görüntüsü alır:
#                    build/screen.png (açılış + komut), build/screen2.png (font değişimi)
set -euo pipefail
cd "$(dirname "$0")"

BUILD=build
IMAGE=$BUILD/os.img
[ -f "$IMAGE" ] || { echo "Önce 'make' çalıştırın."; exit 1; }

# /dev/kvm yazılabilirse donanım hızlandırma, değilse yazılım emülasyonu (TCG).
if [ -w /dev/kvm ]; then ACCEL=kvm; else ACCEL=tcg; fi

# QEMU varsayılan olarak SeaBIOS ile açılır (ayrı firmware dosyası yok); BIOS diskin
# ilk sektörünü 0x7C00'e yükler. -net none: ağdan açılış denemesin.
QEMU_ARGS=(-accel "$ACCEL" -m 256M -drive format=raw,file="$IMAGE" -net none)

if [ "${1:-}" != "--test" ]; then
    exec qemu-system-x86_64 "${QEMU_ARGS[@]}" -serial stdio
fi

# ---------------- Başsız test ----------------
SERIAL=$BUILD/serial.log
rm -f "$SERIAL" $BUILD/screen*.png

# Monitörü (QEMU'nun komut arayüzü) fd 3'ten besliyoruz: sendkey, screendump, quit.
exec 3> >(exec qemu-system-x86_64 "${QEMU_ARGS[@]}" -display none \
            -serial file:"$SERIAL" -monitor stdio > $BUILD/monitor.log 2>&1)

fail() {
    echo "BAŞARISIZ: $1. Seri log son satırlar:"
    tail -n 15 "$SERIAL" 2>/dev/null || true
    echo quit >&3
    exit 1
}

# wait_for <desen> [saniye]: seri logda satır başında <desen> görünene kadar bekle.
wait_for() {
    for ((t = 0; t < ${2:-60} * 10; t++)); do
        grep -aq "^$1" "$SERIAL" 2>/dev/null && return 0
        sleep 0.1
    done
    fail "'$1' görülmedi"
}

# keys <ad>...: QEMU tuş adlarıyla bas-bırak. Adlar FİZİKSEL tuşu (ABD düzeni) söyler;
# kernel'in Türkçe Q düzeninde ör. "bracket_left" = ğ, "semicolon" = ş, "i" = ı.
keys() {
    for k in "$@"; do echo "sendkey $k" >&3; sleep 0.15; done
}

# type_text <metin>: ASCII harf/rakam/boşluk yazar. Türkçe Q'da 'i' harfi
# ABD düzenindeki ' tuşundadır (o yerde ı var).
type_text() {
    local s=$1 c
    for ((n = 0; n < ${#s}; n++)); do
        c=${s:n:1}
        case $c in
            ' ') keys spc ;;
            i) keys apostrophe ;;
            [A-Z]) keys "shift-${c,,}" ;;
            *) keys "$c" ;;
        esac
    done
}

echo "QEMU başlatıldı (accel=$ACCEL)"
wait_for "Kernel hazir" 60
echo "Açılış tamam: $(grep -a 'selftest' "$SERIAL" | tr -d '\r')"

# 1) Türkçe Q klavye: ğüşıöç, Shift ile büyükleri, AltGr+Q = @,
#    Caps Lock (ı->I, i->İ), Backspace (x silinir)
type_text "yaz Merhaba "
keys bracket_left bracket_right semicolon i comma dot spc
keys shift-bracket_left shift-bracket_right shift-semicolon shift-i shift-apostrophe \
     shift-comma shift-dot spc alt_r-q spc
keys caps_lock i apostrophe caps_lock x backspace ret
wait_for "Merhaba ğüşıöç ĞÜŞIİÖÇ @ Iİ" 20
echo "Klavye tamam: 'Merhaba ğüşıöç ĞÜŞIİÖÇ @ Iİ' geri yazıldı"
echo "screendump $BUILD/screen.png -f png" >&3

# 2) Font değişimi + kaydırma: 16x32 fonta geç (64x24 karakter); bellek haritası
#    satırları kırılır, iki komutun çıktısı 24 satırı aşar ve ekran kayar.
type_text "font terminus32"; keys ret
wait_for "Font : terminus32" 20
type_text "bellek"; keys ret
wait_for "  Kullan.*255 MiB" 20
type_text "yardim"; keys ret
wait_for "  font " 20
type_text "yaz Son satir"; keys ret
wait_for "Son satir" 20
echo "Font değişimi ve kaydırma tamam: terminus32"
sleep 1
echo "screendump $BUILD/screen2.png -f png" >&3
sleep 2
echo quit >&3
exec 3>&-
sleep 1
echo "BAŞARILI. Ekran görüntüleri: $BUILD/screen.png, $BUILD/screen2.png"
