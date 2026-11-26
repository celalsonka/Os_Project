/*
 * keyboard.c — PS/2 keyboard driver and the Turkish Q keyboard layout.
 *
 * The keyboard sends a "scancode" whenever a key is pressed or released. A scancode tells
 * the physical position of the key, not the letter; the keyboard layout (here Turkish Q)
 * decides which character it produces. The PS/2 controller (8042) translates codes to
 * "set 1" by default: press = code, release = code | 0x80. Some keys (right Alt = AltGr,
 * keypad Enter) send a 0xE0 prefix first.
 *
 * Every byte raises IRQ 1: the interrupt handler reads it, turns it into a character and
 * hands it to the kernel (kernel_key_pressed, kernel/tty.c), which does the buffering and
 * decides who reads it. Ctrl + letter becomes the traditional terminal control character:
 * Ctrl+C = 0x03. The controller is used as the BIOS left it.
 * Sources: OSDev "PS/2 Keyboard", "8042 PS/2 Controller".
 */
#include "arch.h"
#include "x86_64.h"

#define PS2_DATA          0x60
#define PS2_STATUS        0x64
#define STATUS_OUTPUT_FULL 0x01   /* A byte is waiting to be read */
#define STATUS_FROM_MOUSE  0x20   /* The byte came from the mouse, not the keyboard */

#define SC_RELEASE        0x80    /* Bit 7 is set in release codes */
#define SC_EXTENDED       0xE0
#define SC_LEFT_SHIFT     0x2A
#define SC_RIGHT_SHIFT    0x36
#define SC_CTRL           0x1D    /* With the 0xE0 prefix: right Ctrl */
#define SC_ALT            0x38    /* With the 0xE0 prefix: right Alt (AltGr) */
#define SC_CAPS_LOCK      0x3A
#define SC_ENTER          0x1C    /* With the 0xE0 prefix: keypad Enter */
#define KEY_COUNT         0x58
#define KEY_ESC           0x1B    /* The character code of Esc */
#define CONTROL_MASK      0x1F    /* Ctrl+A = 1 ... Ctrl+Z = 26 */

/* Turkish Q layout: scancode -> Unicode code point. 0 = the key produces no character. */
static const uint16_t keymap_normal[KEY_COUNT] = {
    [0x01] = KEY_ESC,
    [0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '*', '-', '\b', '\t',
    [0x10] = 'q', 'w', 'e', 'r', 't', 'y', 'u', 0x0131 /* ı */, 'o', 'p',
             0x011F /* ğ */, 0x00FC /* ü */, '\n',
    [0x1E] = 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', 0x015F /* ş */, 'i', '"',
    [0x2B] = ',', 'z', 'x', 'c', 'v', 'b', 'n', 'm', 0x00F6 /* ö */, 0x00E7 /* ç */, '.',
    [0x37] = '*', [0x39] = ' ', [0x56] = '<',
};

static const uint16_t keymap_shift[KEY_COUNT] = {
    [0x01] = KEY_ESC,
    [0x02] = '!', '\'', '^', '+', '%', '&', '/', '(', ')', '=', '?', '_', '\b', '\t',
    [0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P',
             0x011E /* Ğ */, 0x00DC /* Ü */, '\n',
    [0x1E] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0x015E /* Ş */, 0x0130 /* İ */,
             0x00E9 /* é */,
    [0x2B] = ';', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', 0x00D6 /* Ö */, 0x00C7 /* Ç */, ':',
    [0x37] = '*', [0x39] = ' ', [0x56] = '>',
};

/* With AltGr (right Alt) held. */
static const uint16_t keymap_altgr[KEY_COUNT] = {
    [0x03] = 0x00A3 /* £ */, '#', '$', 0x00BD /* ½ */, [0x08] = '{', '[', ']', '}', '\\', '|',
    [0x10] = '@', [0x12] = 0x20AC /* € */, [0x1B] = '~', [0x2B] = '`', [0x56] = '|',
};

static bool shift_down, ctrl_down, altgr_down, caps_lock, extended;

/* Letter keys: Caps Lock affects only these. On Turkish Q the three letter rows are
 * unbroken (q..ü, a..i, z..ç), so three ranges are enough. */
static bool is_letter_key(uint8_t sc)
{
    return (sc >= 0x10 && sc <= 0x1B) || (sc >= 0x1E && sc <= 0x28) ||
           (sc >= 0x2C && sc <= 0x34);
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

    if (extended) {             /* Of the prefixed keys only right Ctrl, AltGr and keypad Enter */
        extended = false;
        if (key == SC_CTRL)
            ctrl_down = !released;
        else if (key == SC_ALT)
            altgr_down = !released;
        else if (key == SC_ENTER && !released)
            return '\n';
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
    if (released || key >= KEY_COUNT)
        return 0;
    if (key == SC_CAPS_LOCK) {
        caps_lock = !caps_lock;
        return 0;
    }

    if (ctrl_down)              /* Only ASCII letters have a control character */
        return keymap_normal[key] >= 'a' && keymap_normal[key] <= 'z'
                   ? keymap_normal[key] & CONTROL_MASK : 0;
    if (altgr_down)
        return keymap_altgr[key];
    bool upper = shift_down != (caps_lock && is_letter_key(key));
    return upper ? keymap_shift[key] : keymap_normal[key];
}

/* Drops stale bytes waiting in the controller (e.g. keys pressed during the BIOS). The PIC
 * triggers on the rising edge: if the buffer stays full no new edge comes and the keyboard
 * falls silent. */
void keyboard_init(void)
{
    while (inb(PS2_STATUS) & STATUS_OUTPUT_FULL)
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
