#!/usr/bin/env bash
# run.sh — build/x86_64/os.img'yi QEMU (SeaBIOS) ile çalıştırır.
#   ./run.sh         : Pencereli mod (make run)
#   ./run.sh --test  : Headless mod (make test). Kernel'in beklenen satırı seri port
#                      logunda yazdığını doğrular ve ekran görüntüsü alır.
set -euo pipefail
cd "$(dirname "$0")"

BUILD=build/x86_64
IMAGE=$BUILD/os.img
EXPECTED="Kernel: Asama 4 tamamlandi"   # kernel/main.c sonunda yazdırılır

[ -f "$IMAGE" ] || { echo "Önce 'make' çalıştırın."; exit 1; }

# /dev/kvm yazılabilirse donanım hızlandırma (KVM), değilse yazılım emülasyonu (TCG).
if [ -w /dev/kvm ]; then ACCEL=kvm; else ACCEL=tcg; fi

# QEMU varsayılan olarak SeaBIOS (gerçek bir PC BIOS'u) ile açılır; ayrı firmware
# dosyası gerekmez. -drive ham imajı sanal sabit disk yapar: BIOS ilk sektörünü
# 0x7C00'a yükler. -net none: ağdan boot denemesini kapat.
QEMU_ARGS=(-accel "$ACCEL" -m 256M -drive format=raw,file="$IMAGE" -net none)

if [ "${1:-}" != "--test" ]; then
    exec qemu-system-x86_64 "${QEMU_ARGS[@]}" -serial stdio
fi

# ---------------- Headless test modu ----------------
SERIAL_LOG=$BUILD/serial.log
SCREEN=$BUILD/screen.png
TIMEOUT=${TIMEOUT:-60}
rm -f "$SERIAL_LOG" "$SCREEN"

# QEMU monitörünü stdin'den besleyebilmek için fd 3'e bağlıyoruz.
exec 3> >(exec qemu-system-x86_64 "${QEMU_ARGS[@]}" -display none \
            -serial file:"$SERIAL_LOG" -monitor stdio > "$BUILD/monitor.log" 2>&1)

echo "QEMU başlatıldı (accel=$ACCEL), '$EXPECTED' bekleniyor (en fazla ${TIMEOUT}s)..."
found=0
for ((i = 0; i < TIMEOUT; i++)); do
    if [ -f "$SERIAL_LOG" ] && grep -aq "$EXPECTED" "$SERIAL_LOG"; then found=1; break; fi
    sleep 1
done

if [ $found -eq 1 ]; then
    sleep 2
    echo "screendump $SCREEN -f png" >&3
    sleep 2
fi
echo "quit" >&3
exec 3>&-
sleep 1

if [ $found -eq 1 ]; then
    echo "BAŞARILI: '$EXPECTED' seri port logunda görüldü (${i}s). Ekran görüntüsü: $SCREEN"
    exit 0
else
    echo "BAŞARISIZ: ${TIMEOUT}s içinde yazı görülmedi. Seri log son satırlar:"
    tail -c 2000 "$SERIAL_LOG" 2>/dev/null || true
    exit 1
fi
