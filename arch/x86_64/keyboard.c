/*
 * keyboard.c — PS/2 keyboard driver and the Turkish Q keyboard layout.
 *
 * The keyboard sends a "scancode" whenever a key is pressed or released. A scancode tells
 * the physical position of the key, not the letter; the keyboard layout (Turkish Q,
 * kernel/keymap.c, shared with the USB keyboard) decides which character it produces. The PS/2 controller (8042) translates codes to
 * "set 1" by default: press = code, release = code | 0x80. Some keys (right Alt = AltGr,
 * keypad Enter) send a 0xE0 prefix first.
 *
 * Every byte raises IRQ 1: the interrupt handler reads it, turns it into a character and
 * hands it to the kernel (kernel_key_pressed, kernel/tty.c), which does the buffering and
 * decides who reads it. The controller is used as the BIOS left it.
 * Sources: OSDev "PS/2 Keyboard", "8042 PS/2 Controller".
 */
#include "arch.h"
#include "keymap.h"
#include "x86_64.h"

#define PS2_DATA          0x60
#define PS2_STATUS        0x64
#define STATUS_OUTPUT_FULL 0x01   /* A byte is waiting to be read */
#define STATUS_FROM_MOUSE  0x20   /* The byte came from the mouse, not the keyboard */
#define PS2_STALE_MAX     16      /* More stale bytes than this: there is no controller */

#define SC_RELEASE        0x80    /* Bit 7 is set in release codes */
#define SC_EXTENDED       0xE0
#define SC_LEFT_SHIFT     0x2A
#define SC_RIGHT_SHIFT    0x36
#define SC_CTRL           0x1D    /* With the 0xE0 prefix: right Ctrl */
#define SC_ALT            0x38    /* With the 0xE0 prefix: right Alt (AltGr) */
#define SC_CAPS_LOCK      0x3A
#define SC_ENTER          0x1C    /* With the 0xE0 prefix: keypad Enter */
#define SC_NAV_FIRST      0x47    /* With the 0xE0 prefix, 0x47-0x53: Home, arrows ... Delete */
#define SC_NAV_LAST       0x53

static bool shift_down, ctrl_down, altgr_down, caps_lock, extended;

static uint32_t key_char(uint8_t key)
{
    return keymap_char(key, (shift_down ? MOD_SHIFT : 0) | (ctrl_down ? MOD_CTRL : 0) |
                            (altgr_down ? MOD_ALTGR : 0) | (caps_lock ? MOD_CAPS : 0));
}

/* Handles one scancode; returns the character it produces, or 0. */
static uint32_t handle_scancode(uint8_t sc)
{
    if (sc == SC_EXTENDED) {
        extended = true;
        return 0;
    }
    bool released = sc & SC_RELEASE;
    uint8_t key = sc & ~SC_RELEASE;
    /* Games get every key. The arrow keys are 0xE0 + the keypad 8/4/6/2 codes, so they arrive
     * as those numbers. Some keyboards wrap the arrows in "fake" Shifts (0xE0 0x2A): skipped. */
    if (!(extended && (key == SC_LEFT_SHIFT || key == SC_RIGHT_SHIFT)))
        kernel_key_event(key, !released);

    if (extended) {             /* Of the prefixed keys only these are used */
        extended = false;
        if (key == SC_CTRL)
            ctrl_down = !released;
        else if (key == SC_ALT)
            altgr_down = !released;
        else if (key == SC_ENTER && !released)
            return '\n';
        else if (key >= SC_NAV_FIRST && key <= SC_NAV_LAST && !released)
            return key_char(key);
        return 0;
    }

    if (key == SC_LEFT_SHIFT || key == SC_RIGHT_SHIFT) {
        shift_down = !released;
        return 0;
    }
    if (key == SC_CTRL) {
        ctrl_down = !released;
        return 0;
    }
    if (released)
        return 0;
    if (key == SC_CAPS_LOCK) {
        caps_lock = !caps_lock;
        return 0;
    }
    return key_char(key);
}

/* Drops stale bytes waiting in the controller (e.g. keys pressed during the BIOS). The PIC
 * triggers on the rising edge: if the buffer stays full no new edge comes and the keyboard
 * falls silent. A PC without an 8042 (only a USB keyboard) reads 0xFF from every port, which
 * looks like a full buffer forever: hence the limit. */
void keyboard_init(void)
{
    for (int i = 0; i < PS2_STALE_MAX && (inb(PS2_STATUS) & STATUS_OUTPUT_FULL); i++)
        inb(PS2_DATA);
}

void keyboard_irq(void)
{
    uint8_t status = inb(PS2_STATUS);
    if (!(status & STATUS_OUTPUT_FULL))
        return;
    uint8_t byte = inb(PS2_DATA);           /* Reading empties the controller's buffer */
    if (status & STATUS_FROM_MOUSE)
        return;
    uint32_t c = handle_scancode(byte);
    if (c)
        kernel_key_pressed(c);
}
