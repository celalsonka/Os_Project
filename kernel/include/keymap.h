/*
 * keymap.h — The Turkish Q keyboard layout, shared by the keyboard drivers (PS/2, USB).
 *
 * A key is named by its position number: the PC's "scancode set 1" code (e.g. 0x1E = the key
 * right of Caps Lock). The PS/2 keyboard sends these numbers itself; the USB driver converts
 * its HID usage codes to them. The layout then says which character a key gives.
 */
#ifndef KEYMAP_H
#define KEYMAP_H

#include <stdint.h>

#define KEY_COUNT 0x58          /* Key numbers 0 .. KEY_COUNT-1 */

enum key_modifiers {
    MOD_SHIFT = 1 << 0,
    MOD_CTRL  = 1 << 1,
    MOD_ALTGR = 1 << 2,         /* Right Alt */
    MOD_CAPS  = 1 << 3,         /* Caps Lock is on */
};

/* The Unicode character of a key press, a control character for Ctrl+letter (Ctrl+C = 3),
 * a KEY_NAV_* number (syscall.h) for the arrows, Home, End, Page Up/Down and Delete, or 0 if
 * the key gives nothing. */
uint32_t keymap_char(uint8_t key, int mods);

#endif
