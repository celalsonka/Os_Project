/*
 * fbcon.h — Text console on the framebuffer.
 *
 * The screen is a grid of cells the size of the active font's glyphs. Input is a UTF-8
 * byte stream; '\n', '\r', '\t', '\b' are understood; the screen scrolls when full.
 */
#ifndef FBCON_H
#define FBCON_H

#include <stdbool.h>
#include <stdint.h>

/* The classic 16-colour VGA palette */
enum color {
    COLOR_BLACK, COLOR_BLUE, COLOR_GREEN, COLOR_CYAN,
    COLOR_RED, COLOR_MAGENTA, COLOR_BROWN, COLOR_LIGHT_GRAY,
    COLOR_DARK_GRAY, COLOR_LIGHT_BLUE, COLOR_LIGHT_GREEN, COLOR_LIGHT_CYAN,
    COLOR_LIGHT_RED, COLOR_LIGHT_MAGENTA, COLOR_YELLOW, COLOR_WHITE,
};

/* Sets up the grid for the active font and clears the screen (also after a font change).
 * Not called if fb_init failed; the other functions then do nothing. */
void fbcon_init(void);

void fbcon_putc(char c);
void fbcon_clear(void);
void fbcon_set_color(enum color fg, enum color bg);

/* Shows or hides the cursor (a cell with swapped colours). */
void fbcon_cursor(bool visible);

uint32_t fbcon_cols(void);
uint32_t fbcon_rows(void);

#endif
