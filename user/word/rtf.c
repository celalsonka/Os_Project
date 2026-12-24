/*
 * rtf.c — Reading and writing documents: RTF (with formatting) and plain UTF-8 text.
 *
 * RTF ("Rich Text Format") is Microsoft's text form of a Word document; Word, LibreOffice and
 * WordPad open it. It is ASCII with "control words":
 *   {\rtf1 ... }        a group: formatting changed inside { } ends with it
 *   \b \b0              bold on / off; \i italic, \ul \ulnone underline
 *   \fs20               font size in half points
 *   \pard \qc ... \par  new paragraph settings, centred (\ql left, \qr right); end of paragraph
 *   \u287?              the character U+011F (ğ); '?' is for programs that do not know \u
 *   \'f0                the byte 0xF0 in the document's Windows code page
 * We write only these. Files written by Word contain hundreds more: unknown control words are
 * skipped, and so are whole groups that hold no text (fonts, colours, pictures...).
 * Source: Microsoft "Rich Text Format (RTF) Specification", version 1.9.1.
 */
#include "../../kernel/include/utf8.h"
#include "word.h"

#define MAX_DEPTH   64                  /* Nested groups */
#define MAX_WORD    32                  /* Longest control word */

static char file[FILE_MAX];

/* ---- Sizes ----
 * The letters of size i are 8 + 2i pixels wide at 96 pixels per inch. Courier New letters are
 * 0.6 em wide, so those of 10 + 2.5i points have the same width: lines break at the same word
 * in Word as on our screen. In half points: 20, 25, 30, 35, 40. */
#define HALF_POINTS_MIN  20
#define HALF_POINTS_STEP 5

static uint32_t size_from_half_points(long n)
{
    long size = (n - HALF_POINTS_MIN + HALF_POINTS_STEP / 2) / HALF_POINTS_STEP;    /* Nearest */
    return (uint32_t)(n < HALF_POINTS_MIN ? 0 : size >= SIZE_COUNT ? SIZE_COUNT - 1 : size) << SIZE_SHIFT;
}

/* ---- Reading ---- */

static struct state {                   /* What { saves and } restores */
    uint32_t style;
    uint32_t align;
    long unicode_fallback;              /* \ucN: characters to skip after each \u */
    bool skip;                          /* Inside a group without text */
} state;
static struct state stack[MAX_DEPTH];
static long to_skip;                    /* Fallback characters still to skip */
static bool full;

static void add(uint32_t c)
{
    if (state.skip)
        return;
    if (to_skip > 0) {
        to_skip--;
        return;
    }
    uint32_t cell = (c > 0xFFFF ? '?' : c) | state.style;
    if (c == '\n')
        cell |= state.align << ALIGN_SHIFT;
    if (!doc_append(cell))
        full = true;
}

/* A byte of Windows code page 1254 (Turkish). It is Latin-1 except for six letters and the
 * punctuation in 0x80-0x9F. */
static uint32_t from_cp1254(uint32_t byte)
{
    switch (byte) {
    case 0x80: return 0x20AC;           /* € */
    case 0x85: return 0x2026;           /* ... */
    case 0x91: return 0x2018;           /* The four curved quotes */
    case 0x92: return 0x2019;
    case 0x93: return 0x201C;
    case 0x94: return 0x201D;
    case 0x95: return 0x2022;           /* Bullet */
    case 0x96: return 0x2013;           /* En and em dash */
    case 0x97: return 0x2014;
    case 0xD0: return 0x011E;           /* Ğ */
    case 0xDD: return 0x0130;           /* İ */
    case 0xDE: return 0x015E;           /* Ş */
    case 0xF0: return 0x011F;           /* ğ */
    case 0xFD: return 0x0131;           /* ı */
    case 0xFE: return 0x015F;           /* ş */
    default:   return byte;
    }
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : 0;
}

static void control_word(const char *w, bool has_number, long n)
{
    /* Groups that hold something other than the document's text */
    static const char *const no_text[] = { "fonttbl", "colortbl", "stylesheet", "info", "pict",
                                           "object", "header", "headerl", "headerr", "headerf",
                                           "footer", "footerl", "footerr", "footerf", "footnote" };
    static const struct { const char *word; uint32_t c; } characters[] = {
        { "par", '\n' }, { "line", '\n' }, { "row", '\n' }, { "tab", '\t' }, { "cell", '\t' },
        { "emdash", 0x2014 }, { "endash", 0x2013 }, { "bullet", 0x2022 }, { "lquote", 0x2018 },
        { "rquote", 0x2019 }, { "ldblquote", 0x201C }, { "rdblquote", 0x201D },
    };
    static const struct { const char *word; uint32_t bit; } styles[] = {
        { "b", BOLD }, { "i", ITALIC }, { "ul", UNDERLINE },
    };
    for (size_t i = 0; i < sizeof(no_text) / sizeof(no_text[0]); i++)
        if (strcmp(w, no_text[i]) == 0)
            state.skip = true;
    for (size_t i = 0; i < sizeof(characters) / sizeof(characters[0]); i++)
        if (strcmp(w, characters[i].word) == 0)
            add(characters[i].c);
    for (size_t i = 0; i < sizeof(styles) / sizeof(styles[0]); i++)
        if (strcmp(w, styles[i].word) == 0)     /* \b0 = off; \b and \b1 = on */
            state.style = has_number && n == 0 ? state.style & ~styles[i].bit : state.style | styles[i].bit;

    if (strcmp(w, "ulnone") == 0)
        state.style &= ~UNDERLINE;
    else if (strcmp(w, "plain") == 0)
        state.style = 0;
    else if (strcmp(w, "fs") == 0)
        state.style = (state.style & ~SIZE_MASK) | size_from_half_points(n);
    else if (strcmp(w, "pard") == 0 || strcmp(w, "ql") == 0 || strcmp(w, "qj") == 0)
        state.align = ALIGN_LEFT;               /* We have no justified text */
    else if (strcmp(w, "qc") == 0)
        state.align = ALIGN_CENTER;
    else if (strcmp(w, "qr") == 0)
        state.align = ALIGN_RIGHT;
    else if (strcmp(w, "uc") == 0)
        state.unicode_fallback = n;
    else if (strcmp(w, "u") == 0) {             /* A signed 16-bit number */
        to_skip = 0;
        add((uint32_t)n & 0xFFFF);
        to_skip = state.unicode_fallback;
    }
}

static bool read_rtf(const char *p, const char *end)
{
    int depth = 0;
    state = (struct state){ .unicode_fallback = 1 };
    to_skip = 0;
    while (p < end) {
        char c = *p++;
        if (c == '{') {
            if (depth == MAX_DEPTH)
                return false;
            stack[depth++] = state;
            to_skip = 0;
        } else if (c == '}') {
            if (depth == 0)
                return false;
            if (depth == 1) {                   /* The end of the document: its last mark */
                text[length - 1] = '\n' | state.style | state.align << ALIGN_SHIFT;
                return true;
            }
            state = stack[--depth];
            to_skip = 0;
        } else if (c != '\\') {
            if (c != '\r' && c != '\n')         /* Line breaks in the file mean nothing */
                add(from_cp1254((uint8_t)c));
        } else if ((*p | 0x20) >= 'a' && (*p | 0x20) <= 'z') {
            char word[MAX_WORD];
            int len = 0;
            for (; (*p | 0x20) >= 'a' && (*p | 0x20) <= 'z'; p++)
                if (len < MAX_WORD - 1)
                    word[len++] = *p;
            word[len] = '\0';
            bool negative = *p == '-', has_number = false;
            long n = 0;
            if (negative)
                p++;
            for (; *p >= '0' && *p <= '9'; p++) {
                has_number = true;
                n = (n * 10 + (*p - '0')) & 0xFFFFFFF;      /* Kept small: a damaged file */
            }
            if (*p == ' ')                      /* One space ends the word and is part of it */
                p++;
            control_word(word, has_number, negative ? -n : n);
        } else {                                /* A control symbol: one character */
            c = *p++;
            if (c == '\'' && end - p >= 2) {
                add(from_cp1254((uint32_t)(hex_digit(p[0]) << 4 | hex_digit(p[1]))));
                p += 2;
            } else if (c == '*') {              /* \*: "skip this group if you do not know it" */
                state.skip = true;
            } else if (c == '~') {
                add(' ');                       /* A space that does not break the line */
            } else if (c == '\n' || c == '\r') {
                add('\n');
            } else if (c == '\\' || c == '{' || c == '}') {
                add((uint8_t)c);
            }
        }
    }
    return false;                               /* Cut short: the last } is missing */
}

static void read_text(const char *p, const char *end)
{
    struct utf8_decoder decoder = { 0 };
    uint32_t c;
    state = (struct state){ 0 };
    to_skip = 0;
    for (; p < end; p++)
        if (utf8_decode(&decoder, (uint8_t)*p, &c) && (c >= ' ' || c == '\n' || c == '\t'))
            add(c);
}

static bool starts_with(const char *s, const char *prefix)
{
    while (*prefix && *s == *prefix) {
        s++;
        prefix++;
    }
    return *prefix == '\0';
}

bool file_load(const char *name)
{
    long expected = file_size(name);
    if (FAILED(expected) || expected >= FILE_MAX)
        return false;
    long size = file_read(name, file, FILE_MAX - 1);
    if (FAILED(size))
        return false;
    file[size] = '\0';                          /* Stops the scans above at the end of the file */
    doc_clear();
    full = false;
    bool ok = true;
    if (starts_with(file, "{\\rtf"))
        ok = read_rtf(file, file + size);
    else
        read_text(file, file + size);
    if (!ok || full) {                          /* Half a document must not be saved over the file */
        doc_clear();
        return false;
    }
    doc_move(0, false);
    return true;
}

/* ---- Writing ---- */

static size_t used;

static void put_char(char c)
{
    if (used < FILE_MAX)
        file[used++] = c;
    else
        full = true;
}

static void put(const char *s)
{
    while (*s)
        put_char(*s++);
}

static void put_number(uint32_t n)
{
    if (n >= 10)
        put_number(n / 10);
    put_char((char)('0' + n % 10));
}

/* The control words that turn the look "from" into "to". */
static void put_style(uint32_t from, uint32_t to)
{
    uint32_t changed = from ^ to;
    if (changed & BOLD)
        put(to & BOLD ? "\\b" : "\\b0");
    if (changed & ITALIC)
        put(to & ITALIC ? "\\i" : "\\i0");
    if (changed & UNDERLINE)
        put(to & UNDERLINE ? "\\ul" : "\\ulnone");
    if (changed & SIZE_MASK) {
        put("\\fs");
        put_number(HALF_POINTS_MIN + CELL_SIZE(to) * HALF_POINTS_STEP);
    }
    if (changed)
        put_char(' ');
}

static void write_rtf(void)
{
    static const char *const alignment[] = { "\\pard\\ql ", "\\pard\\qc ", "\\pard\\qr " };
    uint32_t now = 0, align = ALIGN_LEFT;       /* What the reader has been told so far */
    /* A4 paper with 1 inch margins (view.c), in twips = 1/1440 inch */
    put("{\\rtf1\\ansi\\ansicpg1254\\deff0{\\fonttbl{\\f0\\fmodern Courier New;}}\n"
        "\\paperw11906\\paperh16838\\margl1440\\margr1440\\margt1440\\margb1440\n\\f0\\fs20 ");
    for (int i = 0; i < length; i++) {
        if (i == 0 || CELL_CHAR(text[i - 1]) == '\n') {
            uint32_t wanted = CELL_ALIGN(text[paragraph_mark(i)]);
            if (wanted != align)                /* Paragraphs inherit the alignment before them */
                put(alignment[wanted]);
            align = wanted;
        }
        uint32_t c = CELL_CHAR(text[i]);
        put_style(now, text[i] & STYLE_MASK);
        now = text[i] & STYLE_MASK;
        if (c == '\n') {
            if (i < length - 1)                 /* The end of the file ends the last paragraph */
                put("\\par\n");
        } else if (c == '\t') {
            put("\\tab ");
        } else if (c >= 0x80) {
            put("\\u");
            if (c >= 0x8000) {                  /* Signed 16-bit */
                put_char('-');
                c = 0x10000 - c;
            }
            put_number(c);
            put_char('?');
        } else {
            if (c == '\\' || c == '{' || c == '}')
                put_char('\\');
            put_char((char)c);
        }
    }
    put("}\n");
}

static void write_text(void)
{
    for (int i = 0; i < length; i++) {
        char bytes[5];
        if (i == length - 1 && i == paragraph_start(i))
            break;                              /* The text already ended with a line break */
        bytes[utf8_encode(CELL_CHAR(text[i]), bytes)] = '\0';
        put(bytes);
    }
}

bool is_rtf_name(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && name[n - 4] == '.' && (name[n - 3] | 0x20) == 'r' &&
           (name[n - 2] | 0x20) == 't' && (name[n - 1] | 0x20) == 'f';
}

bool file_save(const char *name)
{
    used = 0;
    full = false;
    if (is_rtf_name(name))
        write_rtf();
    else
        write_text();
    if (full || FAILED(file_write(name, file, used)))
        return false;
    modified = false;
    return true;
}
