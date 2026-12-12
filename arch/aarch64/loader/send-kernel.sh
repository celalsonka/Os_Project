#!/usr/bin/env bash
# send-kernel.sh — Sends a kernel to the UART chain loader (loader.S) running on the Pi.
#   send-kernel.sh <kernel8.img> <serial port>     e.g. /dev/ttyUSB0 (make ARCH=aarch64 send)
# Format: "BOOT", the size (4 bytes, little-endian), the image, the checksum (4 bytes: the sum
# of all image bytes modulo 2^32). The loader's answer appears in your serial terminal.
set -euo pipefail
kernel=$1
port=$2

# A real serial port: 115200 baud, "raw" = bytes pass unchanged (no line editing, no \n -> \r\n)
[ -c "$port" ] && stty -F "$port" 115200 raw -echo

# le32 <n>: the number as 4 bytes, least significant first
le32() {
    printf "$(printf '\\x%02x\\x%02x\\x%02x\\x%02x' $(($1 & 255)) $(($1 >> 8 & 255)) \
                                                     $(($1 >> 16 & 255)) $(($1 >> 24 & 255)))"
}

size=$(stat -c %s "$kernel")
sum=$(od -An -v -tu1 "$kernel" | awk '{ for (i = 1; i <= NF; i++) s += $i } END { print s % 4294967296 }')
{ printf BOOT; le32 "$size"; cat "$kernel"; le32 "$sum"; } > "$port"
echo "Sent $kernel ($size bytes, checksum $sum) to $port"
