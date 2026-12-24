/*
 * word.h — What the parts of the word processor share.
 *
 *   word.c   keys, commands, questions (main)     view.c  lines, pages, drawing
 *   doc.c    text, selection, clipboard, undo     font.c  the letters' shapes
 *   rtf.c    files -> document -> files
 *
 * The document is one array of 32-bit cells. A cell is a character together with its look:
 *   bits 0-15 code point | 16 bold | 17 italic | 18 underline | 19-21 size | 22-23 alignment
 * A paragraph ends with a '\n' cell, the "paragraph mark"; the alignment of the whole paragraph
 * is kept in its mark. The document always ends with a mark, which cannot be deleted, so every
 * position belongs to a paragraph. (Microsoft Word stores paragraphs the same way.)
 */
#ifndef WORD_H
#define WORD_H

#include "ulib.h"

#define MAX_TEXT      32768             /* Cells: about 12 full pages */
#define FILE_MAX      (256 * 1024)      /* The most the kernel moves in one call */

#define CELL_CHAR(c)  ((c) & 0xFFFF)
#define BOLD          (1u << 16)
#define ITALIC        (1u << 17)
#define UNDERLINE     (1u << 18)
#define SIZE_SHIFT    19
#define SIZE_MASK     (7u << SIZE_SHIFT)
#define CELL_SIZE(c)  (((c) & SIZE_MASK) >> SIZE_SHIFT)
#define ALIGN_SHIFT   22
#define ALIGN_MASK    (3u << ALIGN_SHIFT)
#define CELL_ALIGN(c) (((c) & ALIGN_MASK) >> ALIGN_SHIFT)
#define STYLE_MASK    (BOLD | ITALIC | UNDERLINE | SIZE_MASK)

enum align { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

/* ---- doc.c ---- */
extern uint32_t text[MAX_TEXT];
extern int length;                      /* Cells in use, including the last paragraph mark */
extern int cursor;                      /* The next character goes before this cell */
extern int anchor;                      /* Other end of the selection; == cursor: nothing selected */
extern uint32_t style;                  /* Look of the next typed character */
extern bool modified;                   /* Changed since the last save */

void doc_clear(void);                   /* An empty document, with no undo history */
bool doc_append(uint32_t cell);         /* Used while loading: adds before the last mark */
int selection_start(void);
int selection_end(void);
void doc_move(int to, bool select);     /* Moves the cursor; select: extends the selection */
int paragraph_start(int at);
int paragraph_mark(int at);             /* Where the mark of at's paragraph is */
int word_left(int at);
int word_right(int at);
bool doc_type(uint32_t c);              /* Typed character or '\n'; false: document full */
void doc_backspace(void);
void doc_delete(void);
void doc_toggle(uint32_t bit);          /* BOLD, ITALIC or UNDERLINE */
void doc_resize(int step);              /* +1 bigger, -1 smaller */
void doc_align(enum align a);
void doc_copy(void);
void doc_cut(void);
bool doc_paste(void);                   /* false: document full */
bool doc_undo(void);
bool doc_redo(void);
bool doc_find(const char *utf8);        /* Selects the next match after the cursor */

/* ---- rtf.c ---- */
bool is_rtf_name(const char *name);
bool file_load(const char *name);       /* Replaces the document; false: unreadable or too big */
bool file_save(const char *name);       /* .rtf: with formatting; other names: plain text */

/* ---- font.c ---- */
#define SIZE_COUNT 5
struct glyph {
    const uint8_t *bits;                /* Rows of 1-bit pixels, the leftmost pixel in bit 7 */
    int width, height, stride;          /* stride: bytes per row */
    int ascent;                         /* Rows above the line the letters stand on */
};
void fonts_init(void);
struct glyph glyph_for(uint32_t cell);

/* ---- view.c ---- */
void view_layout(void);                 /* Breaks the text into lines and pages; after every change */
/* Draws everything. message: shown in the bottom line, instead of the counters if not NULL. */
bool view_draw(const char *name, const char *message);
int view_line_up(int lines);            /* Cursor position that many lines above (< 0: below) */
int view_line_start(void);
int view_line_end(void);
void view_forget_column(void);          /* After any key other than up/down (see view_line_up) */
#define PAGE_KEY_LINES 20               /* Page Up / Page Down */

#endif
