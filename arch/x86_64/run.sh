#!/usr/bin/env bash
# run.sh — Runs the x86_64 OS in QEMU (called by make run / make test).
#   run.sh         with a window (make run): boot disk build/x86_64/os.img + user disk user.img
#   run.sh --test  headless (make test): tests the system end to end by sending keys
#                  through the QEMU monitor. Uses a FRESH copy of the user disk (user.img
#                  is not touched) and boots twice to test that files persist.
#                  Screenshots: build/x86_64/screen1..4.png
set -euo pipefail
cd "$(dirname "$0")/../.."          # The project root

BUILD=build/x86_64
[ -f $BUILD/os.img ] || { echo "Run 'make' first."; exit 1; }

# Hardware acceleration (KVM) if /dev/kvm is writable, otherwise software emulation (TCG).
if [ -w /dev/kvm ]; then ACCEL=kvm; else ACCEL=tcg; fi

# QEMU boots with SeaBIOS by default. Primary IDE channel: index 0 = master (boot disk),
# index 1 = slave (user disk). -net none: no network boot attempt.
qemu_args() {
    echo -accel "$ACCEL" -m 256M -net none \
         -drive format=raw,if=ide,index=0,file=$BUILD/os.img \
         -drive format=raw,if=ide,index=1,file="$1"
}

# Only a USB keyboard: an xHCI controller, a hub on its port 1 and a USB keyboard on the hub's
# port 2 (as on the Pi 4, where every socket is behind a hub), and no PS/2 controller
# (i8042=off), so every key must come through kernel/usb.c.
USB_ONLY="-M pc,i8042=off -device qemu-xhci,id=xhci -device usb-hub,bus=xhci.0,port=1
          -device usb-kbd,bus=xhci.0,port=1.2"

if [ "${1:-}" != "--test" ]; then
    # USB=1 make run: type on the USB keyboard instead of the PS/2 one
    exec qemu-system-x86_64 $(qemu_args user.img) $([ "${USB:-}" = 1 ] && echo $USB_ONLY) -serial stdio
fi

# ---------------- Headless test ----------------
DISK=$BUILD/test-disk.img
cp $BUILD/user-empty.img $DISK
rm -f $BUILD/screen*.png $BUILD/serial*.log

# start <session> [more QEMU arguments]: starts QEMU; its monitor (sendkey, screendump, quit)
# is fed from fd 3.
start() {
    SERIAL=$BUILD/serial$1.log
    rm -f "$SERIAL"         # A stale "Kernel ready" must not fool us: keys sent during boot are lost
    exec 3> >(exec qemu-system-x86_64 $(qemu_args $DISK) ${2:-} -display none \
                -serial file:"$SERIAL" -monitor stdio > $BUILD/monitor$1.log 2>&1)
    wait_for "Kernel ready" 60
}

stop() {
    echo quit >&3
    exec 3>&-
    sleep 2                 # Let QEMU close the disk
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

# keys <name>...: press and release keys by their QEMU names (= PHYSICAL keys of a US layout).
keys() {
    for k in "$@"; do echo "sendkey $k" >&3; sleep 0.12; done
}

# type_text <text>: types text using the physical keys of the kernel's Turkish Q layout.
type_text() {
    local s=$1 c
    for ((n = 0; n < ${#s}; n++)); do
        c=${s:n:1}
        case $c in
            ' ') keys spc ;;        i) keys apostrophe ;;     ı) keys i ;;
            ğ) keys bracket_left ;; ü) keys bracket_right ;;  ş) keys semicolon ;;
            ö) keys comma ;;        ç) keys dot ;;            .) keys slash ;;
            ,) keys backslash ;;    ';') keys shift-backslash ;; '"') keys grave_accent ;;
            :) keys shift-slash ;;  +) keys shift-4 ;;        =) keys shift-0 ;;
            '*') keys minus ;;      -) keys equal ;;          '/') keys shift-7 ;;
            '<') keys less ;;       '>') keys shift-less ;;   '%') keys shift-5 ;;
            '(') keys shift-8 ;;    ')') keys shift-9 ;;      '&') keys shift-6 ;;
            '{') keys alt_r-7 ;;    '}') keys alt_r-0 ;;      '[') keys alt_r-8 ;;
            ']') keys alt_r-9 ;;    '\') keys alt_r-minus ;;  '#') keys alt_r-3 ;;
            '!') keys shift-1 ;;    _) keys shift-equal ;;    [A-Z]) keys "shift-${c,,}" ;;
            *) keys "$c" ;;
        esac
    done
}

# run <command> <expected>: types a command, presses Enter, waits for the expected line.
run() {
    type_text "$1"; keys ret
    wait_for "$2"
}

echo "QEMU started (accel=$ACCEL)"
start 1
echo "Boot ok: $(grep -a 'selftest' "$SERIAL" | tr -d '\r')"

# 1) Keyboard: Turkish Q, Shift, AltGr+Q = @, Caps Lock (ı->I, i->İ), Backspace
type_text "echo Hello ğüşıöç "
keys shift-bracket_left shift-bracket_right shift-semicolon shift-i shift-apostrophe \
     shift-comma shift-dot spc alt_r-q spc caps_lock i apostrophe caps_lock x backspace ret
wait_for "Hello ğüşıöç ĞÜŞIİÖÇ @ Iİ"
echo "1 keyboard ok"
screenshot 1

# 2) Font change + scrolling (16x32 font: 64x24 characters)
run "font terminus32" "Font  : terminus32"
run "mem" "  Total usable.*255 MiB"
run "help" "  fault "
run "font terminus16" "Font  : terminus16"
echo "2 fonts and scrolling ok"

# 3) Programs, tasks, memory protection. Task ids: 1 = idle, then in order.
run "ls" "  readme.txt "
run "hello" "Hello! I am a program running in user mode"
run "colors" "colors: drew 60 frames"           # Pixels through the draw system call
screenshot draw
run "bigprog" "bigprog: 12 MiB program; .* same as whole"   # Big program, file read from any offset
run "counter &" "\\[5\\] counter running in the background"
run "ps" "  5 .*counter"
wait_for "counter: 5"
run "crash" "Program fault: #PF Page fault.*address 0x100000"
wait_for "crash: the kernel refused a bad address"
wait_for "\\[crash\\] exit code 255"
echo "3 programs, multitasking and memory protection ok"

# 4) Keyboard input (read), Ctrl+C, a program starting programs (spawn/wait)
run "greet" "What is your name?"
run "Ada" "Hello, Ada!"
run "spin" "spin: entering an endless loop"
keys ctrl-c
wait_for "\\^C"
run "uptime" "Up for"
run "minish" "minish: type a program name"
run "hello" "(exit code 0)"
run "exit" ""
echo "4 input, Ctrl+C and spawn/wait ok"

# 5) Files, and writing + compiling a C program inside the OS
run "echo note > note.txt" ""
run "cat note.txt" "note"
run "cp note.txt copy.txt" ""
run "rm note.txt" ""
run "rm hello" "rm: system files are read-only"
run "edit test.c" "New file: test.c"
run "i" "(end with a line"
type_text 'int main() {'; keys ret
type_text 'int s = 0;'; keys ret
type_text 'for (int i = 1; i <= 10; i++) s += i;'; keys ret
type_text 'printf("sum=%d\n", s);'; keys ret
type_text 'return 0;'; keys ret
type_text '}'; keys ret
run "." ""
run "w" "Written"
run "q" ""
run "test.c" "sum=55"
run "cc primes.c" "cc: wrote primes"
run "primes" "There are 168 primes"
run "sum.c" "First number:"
run "12" "Second number:"
run "30" "12 + 30 = 42"
run "ls" "  copy.txt "
echo "5 files, editor and C compiler ok"
screenshot 2

# 5b) The word processor: formatting, alignment, selection, copy/paste, undo, find, Turkish
#     letters, all through the read_key system call. What it saved is checked with cat.
type_text "word letter"; keys ret
sleep 2
keys ctrl-e ctrl-b ctrl-g
type_text "Başlık"; keys ret
keys ctrl-b ctrl-k ctrl-l
type_text "ab "; keys ctrl-t; type_text "ğı"; keys ctrl-t
keys shift-home ctrl-c end ret ctrl-v       # A second paragraph with the same text
type_text " gone"; keys ctrl-z              # Undo takes back a word
keys ctrl-f; type_text "BAş"; keys ret      # Selects "Baş" in the title
keys ctrl-u
sleep 1
screenshot word
keys ctrl-s; sleep 1
keys ctrl-q
run "cat letter.rtf" ".*qc .b.ul.fs25 Ba.u351?.ulnone l.u305?k.par"
wait_for ".pard.ql .b0.fs20 ab .i .u287?.u305?.*par"
wait_for ".i0 ab .i .u287?.u305?"
echo "5b word processor ok"
stop

# 6) Persistence and file system integrity: checked on the host with the standard Linux
#    tools, then QEMU boots again from the same disk. This time the only keyboard is a USB
#    keyboard: everything below is typed through the xHCI driver.
fsck.fat -n $DISK > /dev/null || { echo "FAILED: fsck.fat reports errors"; fsck.fat -n $DISK; exit 1; }
mtype -i $DISK ::test.c | grep -q 'printf("sum=%d' || { echo "FAILED: test.c not readable on the host"; exit 1; }
start 2 "$USB_ONLY"
grep -aqE "^USB: keyboard on port [0-9]+\.2" "$SERIAL" || fail "no USB keyboard found behind the hub"
run "ls" "  test "
run "test" "sum=55"
echo "6 persistence ok: the compiled program survives a reboot; fsck.fat finds no errors"
type_text "echo ğüşıöç "
keys shift-bracket_left shift-bracket_right shift-semicolon shift-apostrophe shift-comma \
     shift-dot spc alt_r-7 x alt_r-0 spc caps_lock i caps_lock ret
wait_for "ğüşıöç ĞÜŞİÖÇ {x} I"
run "spin" "spin: entering an endless loop"
keys ctrl-c
wait_for "\\[spin\\] exit code 255"
echo "6b USB keyboard ok: Turkish Q, Shift, AltGr, Caps Lock and Ctrl+C through xHCI"
screenshot 3

# 6b2) The word processor from the USB keyboard: the saved document, arrow keys, and key repeat
#      (a USB keyboard does not repeat a held key, the driver does). Saved as plain text.
type_text "word letter.rtf"; keys ret
sleep 2
keys ctrl-end ret
echo "sendkey x 1500" >&3; sleep 2          # Hold the key for 1.5 seconds
keys left delete ctrl-home delete
keys ctrl-w; type_text "letter.txt"; keys ret
sleep 1
keys ctrl-q
run "cat letter.txt" "aşlık"
wait_for "xxxxxxxx"
echo "6b2 word processor ok: document kept, USB arrows and key repeat"

# 6c) DOOM: a 17 MiB program of 80 files with its own C library, reading its 4 MiB game data
#     with file_read_at, drawing frames (draw) and reading key presses and releases
#     (key_event), here from the USB keyboard. Its menu is opened and the game quit with keys;
#     the kernel then gives the screen back to the console, and the shell gets the keys again.
run "doom" "I_InitGraphics: Auto-scaling"
wait_for " adding doom1.wad"
sleep 6                                     # The title screen, then the first demo
screenshot doom
keys esc; sleep 1; keys up; sleep 1; keys ret; sleep 1; keys y   # Menu > Quit Game > yes
sleep 5                                     # DOOM waits 3 s after "yes" (its quit sound)
run "echo doom done" "doom done"
echo "6c DOOM ok: game data loaded, frames drawn, quit through its menu with key events"

# 7) Kernel exception: reading address 0 -> register dump and panic (the system halts)
run "fault" "EXCEPTION: #PF Page fault.*address 0x0"
wait_for "PANIC: CPU exception in the kernel"
echo "7 exception handler ok"
screenshot 4
stop
echo "PASSED. Screenshots: $BUILD/screen1..4.png, screendraw.png, screenword.png, screendoom.png"
