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
[ -f $BUILD/sd.img ] || { echo "Run 'make ARCH=aarch64' first."; exit 1; }

# qemu_args <sd card image> [program started at 0x80000, default kernel8.img]
qemu_args() {
    echo -M raspi4b -kernel ${2:-$BUILD/kernel8.img} -drive if=sd,format=raw,file="$1"
}

if [ "${1:-}" != "--test" ]; then
    exec qemu-system-aarch64 $(qemu_args $BUILD/sd.img) -serial stdio
fi

# ---------------- Headless test ----------------
# A fresh copy of the SD card; it boots twice to test that files persist.
DISK=$BUILD/test-sd.img
cp $BUILD/sd.img $DISK
# Where the user partition starts (bytes), from the partition table
USER_OFFSET=$(( $(sfdisk -d $DISK | awk -F'[=,]' '/test-sd.img2/ {print $2+0}') * 512 ))
# The compiler test goes onto the user partition: the host cannot run aarch64 programs, so the
# code of cc's aarch64 back end is tested here, inside the OS (mtools: "image@@offset").
mcopy -i $DISK@@$USER_OFFSET tests/cc_test.c ::
rm -f $BUILD/screen*.png $BUILD/serial*.log

# start <session> [program] [first line to wait for]: starts QEMU. Its serial port is a pair of named pipes (fifos):
# writing to serial.in types on the Pi's UART, everything the Pi sends goes to serial<n>.log.
# The QEMU monitor (screendump, quit) is fed from fd 3, the serial input from fd 4.
start() {
    SERIAL=$BUILD/serial$1.log
    PIPE=$BUILD/serial-pipe
    rm -f "$SERIAL" $PIPE.in $PIPE.out
    mkfifo $PIPE.in $PIPE.out
    cat $PIPE.out > "$SERIAL" &
    exec 3> >(exec qemu-system-aarch64 $(qemu_args $DISK ${2:-}) -display none \
                -chardev pipe,id=uart,path=$PIPE -serial chardev:uart \
                -monitor stdio > $BUILD/monitor$1.log 2>&1)
    exec 4> $PIPE.in
    wait_for "${3:-Kernel ready}" 90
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

# type_text <text>: types on the serial port, a character at a time like a person would.
# UTF-8 text is sent as it is: the kernel decodes it (serial.c).
type_text() {
    local s=$1
    for ((n = 0; n < ${#s}; n++)); do
        printf '%s' "${s:n:1}" >&4
        sleep 0.02
    done
}

# run <command> <expected>: types a command, presses Enter (a terminal sends \r), waits for the
# expected line.
run() {
    type_text "$1"
    printf '\r' >&4
    wait_for "$2"
}

echo "QEMU raspi4b started"
start 1
echo "Boot ok: $(grep -a 'selftest' "$SERIAL" | tr -d '\r')"

# 1) Keyboard = the serial port: UTF-8 Turkish letters, Backspace (DEL, 0x7F)
type_text "echo Hello ğüşıöç ĞÜŞIİÖÇ @ x"
printf '\x7f\r' >&4
wait_for "Hello ğüşıöç ĞÜŞIİÖÇ @ $(printf '\r')\?$"
echo "1 serial keyboard ok"
screenshot 1

# 2) Font change + scrolling, memory map from the firmware
run "font terminus32" "Font  : terminus32"
run "mem" "  Total usable"
run "help" "  fault "
run "font terminus16" "Font  : terminus16"
echo "2 fonts and scrolling ok"

# 3) Programs (built with the cross compiler), tasks, memory protection
run "ls" "  readme.txt "
run "hello" "Hello! I am a program running in user mode"
run "colors" "colors: drew 60 frames"           # Pixels through the draw system call
screenshot draw
run "bigprog" "bigprog: 12 MiB program; .* same as whole"   # Big program, file read from any offset
run "counter &" "\\[5\\] counter running in the background"
run "ps" "  5 .*counter"
wait_for "counter: 5"
run "crash" "Program fault: Data abort.*address 0x100000"
wait_for "crash: the kernel refused a bad address"
wait_for "\\[crash\\] exit code 255"
echo "3 programs, multitasking and memory protection ok"

# 4) Keyboard input (read), Ctrl+C (byte 3), spawn/wait
run "greet" "What is your name?"
run "Ada" "Hello, Ada!"
run "spin" "spin: entering an endless loop"
printf '\x03' >&4
wait_for "\\^C"
run "uptime" "Up for"
run "minish" "minish: type a program name"
run "hello" "(exit code 0)"
run "exit" ""
echo "4 input, Ctrl+C and spawn/wait ok"

# 5) Files on the SD card
run "echo note > note.txt" ""
run "cat note.txt" "note"
run "cp note.txt copy.txt" ""
run "rm note.txt" ""
run "rm hello" "rm: system files are read-only"
run "edit test.c" "New file: test.c"
run "i" "(end with a line"
for line in 'int main() {' 'int s = 0;' 'for (int i = 1; i <= 10; i++) s += i;' \
            'printf("sum=%d\n", s);' 'return 0;' '}'; do
    type_text "$line"
    printf '\r' >&4
done
run "." ""
run "w" "Written"
run "q" ""
run "test.c" "sum=55"
run "cc primes.c" "cc: wrote primes"
run "primes" "There are 168 primes"
run "sum.c" "First number:"
run "12" "Second number:"
run "30" "12 + 30 = 42"
run "cc_test.c" "cc_test: 37/37 passed"
run "ls" "  copy.txt "
echo "5 files, editor and C compiler ok"
screenshot 2

# 5b) The word processor. Ctrl + letter is a single byte (Ctrl+A = 1), arrows and other keys are
#     escape sequences (serial.c). What it saved is checked with cat.
type_text "word letter"; printf '\r' >&4
sleep 3
printf '\x05\x02\x07' >&4                    # Ctrl+E centre, Ctrl+B bold, Ctrl+G bigger
type_text "Başlık"
printf '\r\x02\x0b\x0c' >&4                  # Enter, bold off, Ctrl+K smaller, Ctrl+L left
type_text "ab "; printf '\x14' >&4; type_text "ğı"; printf '\x14' >&4     # Ctrl+T italic
printf '\e[1;2H\x03\e[F\r\x16' >&4          # Shift+Home, copy, End, Enter, paste
type_text " gone"; printf '\x1a' >&4         # Undo takes back a word
printf '\x06' >&4; type_text "BAş"; printf '\r\x15' >&4   # Find "Baş", Ctrl+U underline
sleep 2
screenshot word
printf '\x13' >&4; sleep 1                   # Ctrl+S, Ctrl+Q
printf '\x11' >&4
run "cat letter.rtf" ".*qc .b.ul.fs25 Ba.u351?.ulnone l.u305?k.par"
wait_for ".pard.ql .b0.fs20 ab .i .u287?.u305?.*par"
wait_for ".i0 ab .i .u287?.u305?"
echo "5b word processor ok"
stop

# 6) Persistence and file system integrity: the user partition is checked on the host
dd if=$DISK of=$BUILD/test-user.img bs=512 skip=$(( USER_OFFSET / 512 )) \
   count=$(( $(stat -c %s $BUILD/user-empty.img) / 512 )) status=none
fsck.fat -n $BUILD/test-user.img > /dev/null || { echo "FAILED: fsck.fat reports errors"; fsck.fat -n $BUILD/test-user.img; exit 1; }
mtype -i $BUILD/test-user.img ::test.c | grep -q 'printf("sum=%d' || { echo "FAILED: test.c not readable on the host"; exit 1; }
start 2
run "cat copy.txt" "note"
run "test" "sum=55"
echo "6 persistence ok: the compiled program survives a reboot; fsck.fat finds no errors"

# 6c) DOOM: a 17 MiB program of 80 files with its own C library, reading its 4 MiB game data
#     with file_read_at and drawing frames (draw). The serial port gives characters, not key
#     presses and releases, so here DOOM only plays its demo; Ctrl+C ends it.
type_text "doom"
printf '\r' >&4
wait_for "I_InitGraphics: Auto-scaling" 120
wait_for " adding doom1.wad"
sleep 10                                    # The title screen, then the first demo
screenshot doom
printf '\x03' >&4
wait_for "\\[doom\\] exit code 255"
run "echo doom done" "doom done"
echo "6c DOOM ok: game data loaded, frames drawn, stopped with Ctrl+C"

# 7) Kernel exception: reading address 0 -> register dump and panic (the system halts)
run "fault" "EXCEPTION: Data abort.*address 0x0"
wait_for "PANIC: CPU exception in the kernel"
echo "7 exception handler ok"
screenshot 3
stop

# 8) UART chain loader: QEMU starts loader.img, the kernel arrives over the serial port
start 3 $BUILD/loader.img "loader: ready"
arch/aarch64/loader/send-kernel.sh $BUILD/kernel8.img $BUILD/serial-pipe.in > /dev/null
wait_for "loader: OK"
wait_for "Kernel ready" 90
run "hello" "Hello! I am a program running in user mode"
echo "8 UART chain loader ok"
stop
echo "PASSED. Screenshots: $BUILD/screen1..3.png, screendraw.png, screenword.png, screendoom.png"
