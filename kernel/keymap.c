/*
 * keymap.c — The Turkish Q keyboard layout: key number + modifiers -> character.
 *
 * The key numbers are PC scancode set 1 positions (keymap.h). Ctrl + letter becomes the
 * traditional terminal control character: Ctrl+C = 0x03.
 * Source: OSDev "PS/2 Keyboard" (scancode set 1 key numbers).
 */
#include <stdbool.h>

#include "keymap.h"
#include "syscall.h"

#define KEY_ESC           0x1B    /* The character code of Esc */
#define CONTROL_MASK      0x1F    /* Ctrl+A = 1 ... Ctrl+Z = 26 */

/* Turkish Q layout: key -> Unicode code point. 0 = the key produces no character. */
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

/* The arrow block. Its keys share their numbers with the numeric keypad, which therefore
 * works as arrows too (as on a PC with Num Lock off). */
static const uint32_t keymap_nav[KEY_COUNT] = {
    [0x47] = KEY_NAV_HOME, KEY_NAV_UP, KEY_NAV_PAGE_UP,
    [0x4B] = KEY_NAV_LEFT, [0x4D] = KEY_NAV_RIGHT,
    [0x4F] = KEY_NAV_END, KEY_NAV_DOWN, KEY_NAV_PAGE_DOWN,
    [0x53] = KEY_NAV_DELETE,
};

/* Letter keys: Caps Lock affects only these. On Turkish Q the three letter rows are
 * unbroken (q..ü, a..i, z..ç), so three ranges are enough. */
static bool is_letter_key(uint8_t key)
{
    return (key >= 0x10 && key <= 0x1B) || (key >= 0x1E && key <= 0x28) ||
           (key >= 0x2C && key <= 0x34);
}

uint32_t keymap_char(uint8_t key, int mods)
{
    if (key >= KEY_COUNT)
        return 0;
    if (keymap_nav[key])
        return keymap_nav[key] | (mods & MOD_SHIFT ? KEY_WITH_SHIFT : 0) |
               (mods & MOD_CTRL ? KEY_WITH_CTRL : 0);
    if (mods & MOD_CTRL)        /* Only ASCII letters have a control character */
        return keymap_normal[key] >= 'a' && keymap_normal[key] <= 'z'
                   ? keymap_normal[key] & CONTROL_MASK : 0;
    if (mods & MOD_ALTGR)
        return keymap_altgr[key];
    bool upper = (bool)(mods & MOD_SHIFT) != ((mods & MOD_CAPS) && is_letter_key(key));
    return upper ? keymap_shift[key] : keymap_normal[key];
}
