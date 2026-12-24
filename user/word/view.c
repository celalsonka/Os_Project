/*
 * view.c — From text to picture: breaks the document into lines and pages and draws the screen.
 *
 * The page is a sheet of A4 paper at 96 pixels per inch, so what is on the screen is what the
 * file looks like on paper. Every change lays out the whole document again and every key draws
 * the whole screen again: no bookkeeping of what changed, and fast enough.
 *
 * Coordinates: "document" y runs down through all pages, scroll is the document y shown at
 * the top of the view, the part of the screen between the toolbar and the status line.
 */
#include "word.h"

#define SCREEN_W   1024                 /* The size our boot loaders set up */
#define SCREEN_H   768

#define PAGE_W     794                  /* A4: 210 x 297 mm at 96 pixels per inch */
#define PAGE_H     1123
#define MARGIN     96                   /* 1 inch */
#define TEXT_W     (PAGE_W - 2 * MARGIN)
#define TEXT_H     (PAGE_H - 2 * MARGIN)
#define PAGE_X     ((SCREEN_W - PAGE_W) / 2)
#define PAGE_STEP  (PAGE_H + 20)        /* From the top of one page to the next */
#define PAGE_TOP   16                   /* Desk visible above the first page */
#define TAB_WIDTH  48                   /* Half an inch, as in Word */
#define MARK_W     6                    /* How wide a selected paragraph mark looks */

#define TITLE_H    24
#define TOOL_H     24                   /* One of the two toolbar rows */
#define VIEW_TOP   (TITLE_H + 2 * TOOL_H)
#define STATUS_H   24
#define VIEW_BOTTOM (SCREEN_H - STATUS_H)
#define UI_CHAR_W  8                    /* The user interface uses the smallest font (8x16) */
#define UI_TEXT_DY 4                    /* Centres it in a 24 pixel bar */

#define BLACK      0x000000
#define WHITE      0xFFFFFF
#define TITLE_BLUE 0x2B579A
#define BAR_GRAY   0xF3F3F3
#define BUTTON_ON  0xB5CCEB             /* A switched-on button */
#define KEY_BLUE   0x2B579A             /* Shortcut letters in the toolbar */
#define DESK_GRAY  0xA0A6AE
#define SHADOW     0x7C828A
#define SELECTED   0xADD0FF

static uint32_t screen[SCREEN_H][SCREEN_W];

struct line {
    int start, end;                     /* Cells [start, end) */
    int x;                              /* Of its first letter, from the left margin */
    int y;                              /* Document y of its top */
    int height, ascent;
    int page;
};
static struct line lines[MAX_TEXT];     /* A line has at least one cell */
static int line_count;
static int scroll;
static int wanted_x = -1;               /* Column kept while moving up and down; -1: take the cursor's */

/* ---- Layout ---- */

/* How far a cell moves the next one, when it is itself x pixels from the line's start. */
static int advance(uint32_t cell, int x)
{
    if (CELL_CHAR(cell) == '\n')
        return 0;
    if (CELL_CHAR(cell) == '\t')
        return TAB_WIDTH - x % TAB_WIDTH;
    return glyph_for(cell).width;
}

/* Where the line starting at start ends: after the paragraph mark, or after the last space or
 * hyphen that fits. Spaces may hang over the margin; a word longer than a line is cut. */
static int find_line_end(int start)
{
    int x = 0, after_space = 0;
    for (int i = start;; i++) {
        uint32_t c = CELL_CHAR(text[i]);
        if (c == '\n')
            return i + 1;
        x += advance(text[i], x);
        if (c != ' ' && x > TEXT_W && i > start)
            return after_space ? after_space : i;
        if (c == ' ' || c == '\t' || c == '-')
            after_space = i + 1;
    }
}

static void measure(struct line *l)
{
    int x = 0, width = 0, descent = 0;
    for (int i = l->start; i < l->end; i++) {
        uint32_t c = CELL_CHAR(text[i]);
        if (c == '\n' && i > l->start)          /* The mark counts only in an empty paragraph */
            break;
        struct glyph g = glyph_for(text[i]);
        if (g.ascent > l->ascent)
            l->ascent = g.ascent;
        if (g.height - g.ascent > descent)
            descent = g.height - g.ascent;
        x += advance(text[i], x);
        if (c != ' ')
            width = x;                          /* Spaces at the end do not count for centring */
    }
    l->height = l->ascent + descent;
    l->height += l->height / 8;                 /* A little air between lines */
    uint32_t align = CELL_ALIGN(text[paragraph_mark(l->start)]);
    int room = TEXT_W > width ? TEXT_W - width : 0;
    l->x = align == ALIGN_CENTER ? room / 2 : align == ALIGN_RIGHT ? room : 0;
}

void view_layout(void)
{
    int page = 0, y = 0;                        /* y: within the page's text area */
    line_count = 0;
    for (int start = 0; start < length;) {
        struct line *l = &lines[line_count++];
        *l = (struct line){ .start = start, .end = find_line_end(start) };
        measure(l);
        if (y + l->height > TEXT_H) {
            page++;
            y = 0;
        }
        l->page = page;
        l->y = PAGE_TOP + page * PAGE_STEP + MARGIN + y;
        y += l->height;
        start = l->end;
    }
}

static int line_of(int at)
{
    int i = 0;
    while (lines[i].end <= at)
        i++;
    return i;
}

static int x_of(const struct line *l, int at)
{
    int x = 0;
    for (int i = l->start; i < at; i++)
        x += advance(text[i], x);
    return l->x + x;
}

int view_line_start(void)
{
    return lines[line_of(cursor)].start;
}

int view_line_end(void)
{
    return lines[line_of(cursor)].end - 1;      /* Before the mark, or the space at the break */
}

void view_forget_column(void)
{
    wanted_x = -1;
}

int view_line_up(int count)
{
    int from = line_of(cursor), to = from - count;
    if (to < 0)
        return 0;
    if (to >= line_count)
        return length - 1;
    if (wanted_x < 0)
        wanted_x = x_of(&lines[from], cursor);
    const struct line *l = &lines[to];
    int at = l->start, x = 0;
    while (at < l->end - 1) {                   /* Stop at the letter boundary nearest to wanted_x */
        int w = advance(text[at], x);
        if (l->x + x + w / 2 >= wanted_x)
            break;
        x += w;
        at++;
    }
    return at;
}

/* ---- Drawing ---- */

static int clip_top, clip_bottom;               /* Rows that may be painted */

static void fill(int x, int y, int w, int h, uint32_t color)
{
    int right = x + w < SCREEN_W ? x + w : SCREEN_W;
    int bottom = y + h < clip_bottom ? y + h : clip_bottom;
    for (int j = y > clip_top ? y : clip_top; j < bottom; j++)
        for (int i = x > 0 ? x : 0; i < right; i++)
            screen[j][i] = color;
}

/* Draws a letter standing on row "base". Bold: every pixel also colours the one to its right,
 * so all strokes get thicker. Italic: the higher a row, the further right it goes. */
static void draw_letter(int x, int base, uint32_t cell, uint32_t color)
{
    struct glyph g = glyph_for(cell);
    for (int j = 0; j < g.height; j++) {
        int y = base - g.ascent + j;
        if (y < clip_top || y >= clip_bottom)
            continue;
        int slant = cell & ITALIC ? (g.height - j) / 4 - g.height / 8 : 0;
        for (int i = 0; i < g.width; i++) {
            int px = x + i + slant;
            if (!(g.bits[j * g.stride + i / 8] & (0x80 >> (i % 8))) || px < 0 || px + 1 >= SCREEN_W)
                continue;
            screen[y][px] = color;
            if (cell & BOLD)
                screen[y][px + 1] = color;
        }
    }
}

/* Text of the user interface (ASCII only); returns the x after it. */
static int draw_ui(int x, int bar_y, const char *s, uint32_t color, bool bold)
{
    int base = bar_y + UI_TEXT_DY + glyph_for('H').ascent;
    for (; *s; s++, x += UI_CHAR_W)
        draw_letter(x, base, (uint8_t)*s | (bold ? BOLD : 0), color);
    return x;
}

static int draw_ui_number(int x, int bar_y, long n, uint32_t color)
{
    char digits[21];
    int i = sizeof(digits);
    digits[--i] = '\0';
    do {
        digits[--i] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    return draw_ui(x, bar_y, digits + i, color, false);
}

/* A toolbar entry: the letter pressed with Ctrl, then what it does. */
static int draw_button(int x, int bar_y, const char *key, const char *label, bool on)
{
    int w = (int)(strlen(key) + 1 + strlen(label)) * UI_CHAR_W;
    if (on)
        fill(x - 4, bar_y + 2, w + 8, TOOL_H - 4, BUTTON_ON);
    int after = draw_ui(x, bar_y, key, KEY_BLUE, true);
    return draw_ui(after + UI_CHAR_W, bar_y, label, BLACK, false) + 2 * UI_CHAR_W;
}

static void draw_toolbar(void)
{
    static const char *const size_name[SIZE_COUNT] = { "10 pt", "12.5 pt", "15 pt", "17.5 pt", "20 pt" };
    int y = TITLE_H, x = 12;
    uint32_t align = CELL_ALIGN(text[paragraph_mark(cursor)]);
    fill(0, y, SCREEN_W, 2 * TOOL_H, BAR_GRAY);
    x = draw_ui(x, y, "Ctrl +", BLACK, false) + 2 * UI_CHAR_W;
    x = draw_button(x, y, "B", "Bold", style & BOLD);
    x = draw_button(x, y, "T", "Italic", style & ITALIC);
    x = draw_button(x, y, "U", "Underline", style & UNDERLINE);
    x = draw_button(x + 16, y, "K", "Smaller", false);
    x = draw_button(x, y, "G", "Bigger", false);
    draw_ui(x, y, size_name[CELL_SIZE(style)], BLACK, true);
    x += 9 * UI_CHAR_W;                         /* Fixed, so that the rest does not jump */
    x = draw_button(x + 8, y, "L", "Left", align == ALIGN_LEFT);
    x = draw_button(x, y, "E", "Centre", align == ALIGN_CENTER);
    draw_button(x, y, "R", "Right", align == ALIGN_RIGHT);

    static const struct { const char *key, *label; } commands[] = {
        { "S", "Save" }, { "W", "Save as" }, { "O", "Open" }, { "N", "New" }, { "F", "Find" },
        { "Z", "Undo" }, { "Y", "Redo" }, { "X", "Cut" }, { "C", "Copy" }, { "V", "Paste" },
        { "A", "All" }, { "Q", "Quit" },
    };
    y += TOOL_H;
    x = draw_ui(12, y, "Ctrl +", BLACK, false) + 2 * UI_CHAR_W;
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        x = draw_button(x, y, commands[i].key, commands[i].label, false);
    fill(0, VIEW_TOP - 1, SCREEN_W, 1, SHADOW);
}

static void draw_status(const char *message)
{
    int y = VIEW_BOTTOM, x = 12, line = line_of(cursor), words = 0;
    fill(0, y, SCREEN_W, STATUS_H, BAR_GRAY);
    fill(0, y, SCREEN_W, 1, SHADOW);
    if (message) {
        draw_ui(x, y, message, BLACK, true);
        return;
    }
    for (int i = 0; i < length - 1; i++)        /* Count the ends of words */
        if (CELL_CHAR(text[i]) > ' ' && CELL_CHAR(text[i + 1]) <= ' ')
            words++;
    x = draw_ui(x, y, "Page ", BLACK, false);
    x = draw_ui_number(x, y, lines[line].page + 1, BLACK);
    x = draw_ui(x, y, " of ", BLACK, false);
    x = draw_ui_number(x, y, lines[line_count - 1].page + 1, BLACK);
    x = draw_ui(x, y, "    Line ", BLACK, false);
    x = draw_ui_number(x, y, line + 1, BLACK);
    x = draw_ui(x, y, "    Words ", BLACK, false);
    x = draw_ui_number(x, y, words, BLACK);
    x = draw_ui(x, y, "    Characters ", BLACK, false);
    draw_ui_number(x, y, length - 1, BLACK);
}

static void draw_line(const struct line *l)
{
    int left = PAGE_X + MARGIN + l->x, top = VIEW_TOP + l->y - scroll, x = 0;
    for (int i = l->start; i < l->end; i++) {   /* First the backgrounds: italic letters lean over */
        int w = advance(text[i], x);
        if (i >= selection_start() && i < selection_end())
            fill(left + x, top, w ? w : MARK_W, l->height, SELECTED);
        x += w;
    }
    x = 0;
    for (int i = l->start; i < l->end; i++) {
        int w = advance(text[i], x), base = top + l->ascent;
        if (CELL_CHAR(text[i]) > ' ')
            draw_letter(left + x, base, text[i], BLACK);
        if (text[i] & UNDERLINE)
            fill(left + x, base + 2, w, 1 + (int)CELL_SIZE(text[i]) / 2, BLACK);
        x += w;
    }
}

static void draw_cursor(const struct line *l)
{
    struct glyph g = glyph_for(' ' | style);    /* As high as the next letter will be */
    int x = x_of(l, cursor), top = VIEW_TOP + l->y - scroll + l->ascent - g.ascent;
    if (x > TEXT_W + MARGIN / 2)                /* Many spaces at the end of a line */
        x = TEXT_W + MARGIN / 2;
    fill(PAGE_X + MARGIN + x - 1, top, 2, g.height, BLACK);
}

bool view_draw(const char *name, const char *message)
{
    const struct line *current = &lines[line_of(cursor)];
    int view_height = VIEW_BOTTOM - VIEW_TOP, space = 2 * current->height;
    if (current->y - space < scroll)            /* Keep the cursor's line in view, with */
        scroll = current->y - space;            /* some lines around it */
    if (current->y + current->height + space > scroll + view_height)
        scroll = current->y + current->height + space - view_height;
    if (scroll < 0 || current->y == lines[0].y)
        scroll = 0;                             /* On the first line: show the top of the page */

    clip_top = VIEW_TOP;
    clip_bottom = VIEW_BOTTOM;
    fill(0, VIEW_TOP, SCREEN_W, view_height, DESK_GRAY);
    for (int page = 0; page <= lines[line_count - 1].page; page++) {
        int y = VIEW_TOP + PAGE_TOP + page * PAGE_STEP - scroll;
        fill(PAGE_X + 4, y + 4, PAGE_W, PAGE_H, SHADOW);
        fill(PAGE_X, y, PAGE_W, PAGE_H, WHITE);
    }
    for (int i = 0; i < line_count; i++)
        if (lines[i].y + lines[i].height > scroll && lines[i].y < scroll + view_height)
            draw_line(&lines[i]);
    draw_cursor(current);

    clip_top = 0;
    clip_bottom = SCREEN_H;
    fill(0, 0, SCREEN_W, TITLE_H, TITLE_BLUE);
    int x = draw_ui(12, 0, "Word", WHITE, true);
    x = draw_ui(x, 0, " - ", WHITE, false);
    x = draw_ui(x, 0, name[0] ? name : "Untitled", WHITE, false);
    if (modified)
        draw_ui(x, 0, " (not saved)", WHITE, false);
    draw_toolbar();
    draw_status(message);
    return !FAILED(draw(&screen[0][0], SCREEN_W, SCREEN_H));
}
