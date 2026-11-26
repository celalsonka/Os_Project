/*
 * fbcon.c — Framebuffer metin konsolu.
 *
 * Ekrandaki her hücrenin karakterini ve rengini cells[] dizisinde de tutuyoruz.
 * Böylece kaydırırken framebuffer'dan okumak gerekmez (video belleğinden okumak
 * gerçek donanımda çok yavaştır) ve yalnızca değişen hücreler yeniden çizilir.
 */
#include "fbcon.h"

#include "fb.h"
#include "font.h"
#include "utf8.h"

#define MAX_COLS 256
#define MAX_ROWS 128
#define TAB_SIZE 8

struct cell {
    uint32_t cp;            /* Unicode kod noktası */
    uint8_t fg, bg;         /* enum color */
};

/* VGA paleti (0xRRGGBB). Kaynak: IBM VGA / CGA 16 renk tablosu. */
static const uint32_t palette_rgb[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

static uint32_t palette[16];            /* Framebuffer piksel biçiminde */
static struct cell cells[MAX_ROWS][MAX_COLS];
static uint32_t cols, rows;             /* 0 ise konsol kapalı (framebuffer yok) */
static uint32_t cx, cy;                 /* İmleç: sıradaki karakterin hücresi */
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

/* Hücreyi değiştirir; yalnızca gerçekten değiştiyse çizer. */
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
    case '\b':                          /* Geri git (silmez); satır başındaysa üst satıra */
        if (cx > 0) {
            cx--;
        } else if (cy > 0) {
            cy--;
            cx = cols - 1;
        }
        break;
    default:
        if (cp < 0x20)                  /* Diğer kontrol karakterleri yok sayılır */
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
    /* Izgaraya sığmayan kenar boşlukları dahil bütün ekranı boya */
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
    if (cursor_visible)                 /* İmleç görünürken yazı gelirse (ör. arka plandaki */
        draw_cell(cx, cy, false);       /* bir programdan) imleci eski yerinden sil, yenide çiz */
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
