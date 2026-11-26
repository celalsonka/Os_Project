/*
 * fbcon.c — Text console on the framebuffer.
 *
 * The character and colours of every cell on the screen are also kept in cells[]. So
 * scrolling never reads the framebuffer (reading video memory is very slow on real
 * hardware), and only the cells that actually change are redrawn.
 */
#include "fbcon.h"

#include "fb.h"
#include "font.h"
#include "utf8.h"

#define MAX_COLS 256
#define MAX_ROWS 128
#define TAB_SIZE 8

struct cell {
    uint32_t cp;            /* Unicode code point */
    uint8_t fg, bg;         /* enum color */
};

/* The VGA palette (0xRRGGBB). Source: the IBM VGA / CGA 16-colour table. */
static const uint32_t palette_rgb[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

static uint32_t palette[16];            /* In the framebuffer's pixel format */
static struct cell cells[MAX_ROWS][MAX_COLS];
static uint32_t cols, rows;             /* 0: console off (no framebuffer) */
static uint32_t cx, cy;                 /* Cursor: the cell of the next character */
static uint8_t fg = COLOR_LIGHT_GRAY, bg = COLOR_BLACK;
static struct utf8_decoder decoder;
static bool cursor_visible;

static void draw_cell(uint32_t x, uint32_t y, bool inverted)
{
    const struct font *f = font_current();
    const struct cell *c = &cells[y][x];
    uint32_t front = palette[c->fg], back = palette[c->bg];
    if (inverted) {
        uint32_t t = front;
        front = back;
        back = t;
    }
    fb_draw_bitmap(x * f->width, y * f->height, f->width, f->height,
                   font_glyph(c->cp), f->stride, front, back);
}

/* Changes a cell; draws it only if it really changed. */
static void set_cell(uint32_t x, uint32_t y, uint32_t cp)
{
    struct cell *c = &cells[y][x];
    if (c->cp == cp && c->fg == fg && c->bg == bg)
        return;
    *c = (struct cell){ cp, fg, bg };
    draw_cell(x, y, false);
}

static void scroll(void)
{
    for (uint32_t y = 0; y + 1 < rows; y++) {
        for (uint32_t x = 0; x < cols; x++) {
            struct cell *c = &cells[y][x], *below = &cells[y + 1][x];
            if (c->cp != below->cp || c->fg != below->fg || c->bg != below->bg) {
                *c = *below;
                draw_cell(x, y, false);
            }
        }
    }
    for (uint32_t x = 0; x < cols; x++)
        set_cell(x, rows - 1, ' ');
}

static void newline(void)
{
    cx = 0;
    if (++cy == rows) {
        scroll();
        cy = rows - 1;
    }
}

static void put_codepoint(uint32_t cp)
{
    switch (cp) {
    case '\n':
        newline();
        break;
    case '\r':
        cx = 0;
        break;
    case '\t':
        cx = (cx + TAB_SIZE) / TAB_SIZE * TAB_SIZE;
        if (cx >= cols)
            newline();
        break;
    case '\b':                          /* Step back (does not erase); from column 0 to the line above */
        if (cx > 0) {
            cx--;
        } else if (cy > 0) {
            cy--;
            cx = cols - 1;
        }
        break;
    default:
        if (cp < 0x20)                  /* Other control characters are ignored */
            break;
        set_cell(cx, cy, cp);
        if (++cx == cols)
            newline();
    }
}

void fbcon_init(void)
{
    const struct framebuffer_info *info = fb_info();
    const struct font *f = font_current();
    cols = info->width / f->width;
    rows = info->height / f->height;
    if (cols > MAX_COLS)
        cols = MAX_COLS;
    if (rows > MAX_ROWS)
        rows = MAX_ROWS;
    for (int i = 0; i < 16; i++)
        palette[i] = fb_color(palette_rgb[i]);
    fbcon_clear();
}

void fbcon_clear(void)
{
    if (!cols)
        return;
    /* Paint the whole screen, including margins the grid does not cover */
    const struct framebuffer_info *info = fb_info();
    fb_fill_rect(0, 0, info->width, info->height, palette[bg]);
    for (uint32_t y = 0; y < rows; y++)
        for (uint32_t x = 0; x < cols; x++)
            cells[y][x] = (struct cell){ ' ', fg, bg };
    cx = cy = 0;
}

void fbcon_putc(char c)
{
    uint32_t cp;
    if (!cols || !utf8_decode(&decoder, (uint8_t)c, &cp))
        return;
    if (cursor_visible)                 /* Output while the cursor is shown (e.g. from a */
        draw_cell(cx, cy, false);       /* background program): move the cursor along */
    put_codepoint(cp);
    if (cursor_visible)
        draw_cell(cx, cy, true);
}

void fbcon_set_color(enum color new_fg, enum color new_bg)
{
    fg = (uint8_t)new_fg;
    bg = (uint8_t)new_bg;
}

void fbcon_cursor(bool visible)
{
    cursor_visible = visible;
    if (cols)
        draw_cell(cx, cy, visible);
}

uint32_t fbcon_cols(void) { return cols; }
uint32_t fbcon_rows(void) { return rows; }
