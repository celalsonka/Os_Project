#!/usr/bin/env bash
# run.sh — Runs the Raspberry Pi 4 (aarch64) OS in QEMU's raspi4b machine (make ARCH=aarch64 run/test).
#   run.sh         with a window (the Pi's HDMI screen); the terminal is the Pi's serial port:
#                  type there, as you would in a serial terminal connected to a real Pi
#   run.sh --test  headless: tests the system end to end by typing on the serial port.
#                  Serial log and screenshots: build/aarch64/serial*.log, screen*.png
# QEMU loads kernel8.img at 0x80000 and starts it in EL2, as the Pi firmware does.
set -euo pipefail
cd "$(dirname "$0")/../.."          # The project root

BUILD=build/aarch64
[ -f $BUILD/kernel8.img ] || { echo "Run 'make ARCH=aarch64' first."; exit 1; }

qemu_args() {
    echo -M raspi4b -kernel $BUILD/kernel8.img
}

if [ "${1:-}" != "--test" ]; then
    exec qemu-system-aarch64 $(qemu_args) -serial stdio
fi

# ---------------- Headless test ----------------
rm -f $BUILD/screen*.png $BUILD/serial*.log

# start <session>: starts QEMU. Its serial port is a pair of named pipes (fifos):
# writing to serial.in types on the Pi's UART, everything the Pi sends goes to serial<n>.log.
# The QEMU monitor (screendump, quit) is fed from fd 3, the serial input from fd 4.
start() {
    SERIAL=$BUILD/serial$1.log
    PIPE=$BUILD/serial-pipe
    rm -f "$SERIAL" $PIPE.in $PIPE.out
    mkfifo $PIPE.in $PIPE.out
    cat $PIPE.out > "$SERIAL" &
    exec 3> >(exec qemu-system-aarch64 $(qemu_args) -display none \
                -chardev pipe,id=uart,path=$PIPE -serial chardev:uart \
                -monitor stdio > $BUILD/monitor$1.log 2>&1)
    exec 4> $PIPE.in
}

stop() {
    echo quit >&3
    exec 3>&- 4>&-
    sleep 2
    rm -f $BUILD/serial-pipe.in $BUILD/serial-pipe.out
}

screenshot() {
    sleep 1
    echo "screendump $BUILD/screen$1.png -f png" >&3
    sleep 1
}

fail() {
    echo "FAILED: $1. Last lines of the serial log:"
    tail -n 15 "$SERIAL" 2>/dev/null || true
    echo quit >&3
    exit 1
}

# wait_for <pattern> [seconds]: waits until a line of the serial log starts with <pattern> (grep regex).
wait_for() {
    for ((t = 0; t < ${2:-30} * 10; t++)); do
        grep -aq "^$1" "$SERIAL" 2>/dev/null && return 0
        sleep 0.1
    done
    fail "'$1' not seen"
}

echo "QEMU raspi4b started"
start 1
wait_for "PANIC: arch_paging_init: not written for aarch64 yet" 60
echo "1 boot, EL2 -> EL1, UART, exception vectors, GIC and timer set up"
screenshot 1
stop
echo "PASSED. Serial log: $BUILD/serial1.log"
