/*
 * doc.c — The document: text, selection, clipboard, undo, find. Knows nothing of the screen.
 *
 * Undo keeps whole copies of the document (snapshots) in a ring: simple, and at 128 KiB per
 * copy affordable. A snapshot is taken before a change; typing makes one per word, not one per
 * letter, so that Ctrl+Z takes back a word.
 */
#include "../../kernel/include/utf8.h"
#include "word.h"

#define HISTORY 64                      /* Snapshots kept (8 MiB of .bss) */

uint32_t text[MAX_TEXT];
int length, cursor, anchor;
uint32_t style;
bool modified;

static uint32_t clipboard[MAX_TEXT];
static int clipboard_length;

struct snapshot {
    int length, cursor;
    uint32_t text[MAX_TEXT];
};
static struct snapshot history[HISTORY];
/* Numbers that only grow; the slot is number % HISTORY. States first .. now-1 can be undone
 * to, now+1 .. last redone to. */
static int first, now, last;
static enum change { OTHER, TYPING, DELETING } last_change;

static void take_snapshot(int number)
{
    struct snapshot *s = &history[number % HISTORY];
    s->length = length;
    s->cursor = cursor;
    memcpy(s->text, text, (size_t)length * sizeof(text[0]));
}

static void restore(int number)
{
    const struct snapshot *s = &history[number % HISTORY];
    length = s->length;
    memcpy(text, s->text, (size_t)length * sizeof(text[0]));
    doc_move(s->cursor, false);
    modified = true;
}

/* Called before every change. Changes of the same kind in a row share one snapshot. */
static void before_change(enum change kind)
{
    modified = true;
    if (kind != OTHER && kind == last_change)
        return;
    last_change = kind;
    if (now - first == HISTORY - 1)     /* Full: forget the oldest */
        first++;
    take_snapshot(now++);
    last = now;
}

bool doc_undo(void)
{
    if (now == first)
        return false;
    if (now == last)                    /* The current state is not in the ring yet: redo needs it */
        take_snapshot(now);
    restore(--now);
    return true;
}

bool doc_redo(void)
{
    if (now == last)
        return false;
    restore(++now);
    return true;
}

void doc_clear(void)
{
    text[0] = '\n';
    length = 1;
    cursor = anchor = 0;
    style = 0;
    modified = false;
    first = now = last = 0;
    last_change = OTHER;
}

bool doc_append(uint32_t cell)
{
    if (length == MAX_TEXT)
        return false;
    text[length] = text[length - 1];
    text[length - 1] = cell;
    length++;
    return true;
}

int selection_start(void) { return cursor < anchor ? cursor : anchor; }
int selection_end(void)   { return cursor > anchor ? cursor : anchor; }

int paragraph_start(int at)
{
    while (at > 0 && CELL_CHAR(text[at - 1]) != '\n')
        at--;
    return at;
}

int paragraph_mark(int at)
{
    while (CELL_CHAR(text[at]) != '\n')
        at++;
    return at;
}

void doc_move(int to, bool select)
{
    cursor = to < 0 ? 0 : to > length - 1 ? length - 1 : to;
    if (!select)
        anchor = cursor;
    last_change = OTHER;
    /* Typing goes on in the look of the letter before; at a paragraph's start, of the one after */
    style = text[cursor > paragraph_start(cursor) ? cursor - 1 : cursor] & STYLE_MASK;
}

static bool is_space(uint32_t cell)
{
    uint32_t c = CELL_CHAR(cell);
    return c == ' ' || c == '\t' || c == '\n';
}

int word_left(int at)
{
    while (at > 0 && is_space(text[at - 1]))
        at--;
    while (at > 0 && !is_space(text[at - 1]))
        at--;
    return at;
}

int word_right(int at)
{
    while (at < length - 1 && !is_space(text[at]))
        at++;
    while (at < length - 1 && is_space(text[at]))
        at++;
    return at;
}

static void remove_range(int from, int to)
{
    if (to > length - 1)                /* The last paragraph mark always stays */
        to = length - 1;
    if (to <= from)
        return;
    memmove(text + from, text + to, (size_t)(length - to) * sizeof(text[0]));
    length -= to - from;
    cursor = anchor = from;
}

/* Puts cells in place of the selection. */
static bool insert(const uint32_t *cells, int n)
{
    if (length - (selection_end() - selection_start()) + n > MAX_TEXT)
        return false;
    remove_range(selection_start(), selection_end());
    memmove(text + cursor + n, text + cursor, (size_t)(length - cursor) * sizeof(text[0]));
    memcpy(text + cursor, cells, (size_t)n * sizeof(text[0]));
    length += n;
    cursor = anchor = cursor + n;
    return true;
}

/* An empty paragraph has only its mark to remember the look chosen for it. */
static void style_empty_paragraph(void)
{
    if (CELL_CHAR(text[cursor]) == '\n' && paragraph_start(cursor) == cursor)
        text[cursor] = (text[cursor] & ~STYLE_MASK) | style;
}

bool doc_type(uint32_t c)
{
    uint32_t cell = c | style;
    if (c == '\n')                      /* The new paragraph is aligned like this one */
        cell |= text[paragraph_mark(selection_end())] & ALIGN_MASK;
    before_change(cursor == anchor ? TYPING : OTHER);
    if (!insert(&cell, 1))
        return false;
    last_change = is_space(c) ? OTHER : TYPING;     /* The next word gets its own snapshot */
    if (c == '\n')
        style_empty_paragraph();
    return true;
}

static void delete_range(int from, int to)
{
    before_change(cursor == anchor ? DELETING : OTHER);
    remove_range(from, to);
}

void doc_backspace(void)
{
    if (cursor != anchor)
        delete_range(selection_start(), selection_end());
    else if (cursor > 0)
        delete_range(cursor - 1, cursor);
}

void doc_delete(void)
{
    if (cursor != anchor)
        delete_range(selection_start(), selection_end());
    else if (cursor < length - 1)
        delete_range(cursor, cursor + 1);
}

void doc_toggle(uint32_t bit)
{
    if (cursor == anchor) {
        style ^= bit;
        style_empty_paragraph();
        return;
    }
    before_change(OTHER);
    bool all = true;                    /* Already on everywhere: switch it off */
    for (int i = selection_start(); i < selection_end(); i++)
        all = all && (text[i] & bit);
    for (int i = selection_start(); i < selection_end(); i++)
        text[i] = all ? text[i] & ~bit : text[i] | bit;
    style = all ? style & ~bit : style | bit;
}

static uint32_t resized(uint32_t cell, int step)
{
    int size = (int)CELL_SIZE(cell) + step;
    if (size < 0 || size >= SIZE_COUNT)
        return cell;
    return (cell & ~SIZE_MASK) | (uint32_t)size << SIZE_SHIFT;
}

void doc_resize(int step)
{
    if (cursor != anchor)
        before_change(OTHER);
    for (int i = selection_start(); i < selection_end(); i++)
        text[i] = resized(text[i], step);
    style = resized(style, step);
    if (cursor == anchor)
        style_empty_paragraph();
}

void doc_align(enum align a)
{
    before_change(OTHER);
    /* A selection that ends at the start of a paragraph does not include that paragraph */
    int end = selection_end() > selection_start() ? selection_end() - 1 : cursor;
    for (int i = paragraph_mark(selection_start());; i = paragraph_mark(i + 1)) {
        text[i] = (text[i] & ~ALIGN_MASK) | (uint32_t)a << ALIGN_SHIFT;
        if (i >= end)
            break;
    }
}

void doc_copy(void)
{
    if (cursor == anchor)               /* Nothing selected: keep what was copied before */
        return;
    clipboard_length = selection_end() - selection_start();
    memcpy(clipboard, text + selection_start(), (size_t)clipboard_length * sizeof(text[0]));
}

void doc_cut(void)
{
    if (cursor == anchor)
        return;
    doc_copy();
    delete_range(selection_start(), selection_end());
}

bool doc_paste(void)
{
    if (clipboard_length == 0)
        return true;
    before_change(OTHER);
    return insert(clipboard, clipboard_length);
}

/* Upper and lower case are the same when searching. All four Turkish/English forms of the
 * letter i are too: whether 'I' is the capital of 'i' or 'ı' depends on the language. */
static uint32_t fold(uint32_t c)
{
    if (c == 'I' || c == 0x130 /* İ */ || c == 0x131 /* ı */)
        return 'i';
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7))    /* 0xC0: À ... Þ */
        return c + 0x20;
    if (c == 0x11E /* Ğ */ || c == 0x15E /* Ş */)
        return c + 1;
    return c;
}

bool doc_find(const char *utf8)
{
    uint32_t word[64];
    int n = 0;
    struct utf8_decoder decoder = { 0 };
    for (; *utf8 && n < 64; utf8++)
        if (utf8_decode(&decoder, (uint8_t)*utf8, &word[n]))
            n++;
    if (n == 0)
        return false;
    for (int tried = 0; tried < length; tried++) {      /* From the cursor, around the end */
        int at = (cursor + tried) % length, i = 0;
        while (i < n && at + i < length && fold(CELL_CHAR(text[at + i])) == fold(word[i]))
            i++;
        if (i == n) {
            doc_move(at, false);
            doc_move(at + n, true);
            return true;
        }
    }
    return false;
}
