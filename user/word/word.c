/*
 * word.c — A word processor: "word [file]". This file: keys, commands and questions.
 *
 * The program is a loop: wait for a key, change the document (doc.c), lay it out and draw the
 * whole screen again (view.c). Every command is Ctrl + a letter shown in the toolbar. Ctrl+I is
 * not among them: for a terminal (the Pi's serial keyboard) it is the same key as Tab, as
 * Ctrl+H is Backspace and Ctrl+J and Ctrl+M are Enter.
 */
#include "../../kernel/include/utf8.h"
#include "word.h"

#define CTRL(letter) ((letter) - 'A' + 1)
#define KEY_ESC      0x1B
#define NAME_SIZE    13                 /* "8.3": 8 + '.' + 3 letters, and the final '\0' */
#define FIND_SIZE    64
#define LINE_SIZE    128                /* A line of the status bar */

static char name[NAME_SIZE];            /* Empty: not saved yet */
static const char *message;             /* Shown until the next key */

static void append(char *line, const char *s)
{
    size_t n = strlen(line);
    while (*s && n < LINE_SIZE - 1)
        line[n++] = *s++;
    line[n] = '\0';
}

/* ---- Questions, in the status line ---- */

/* Edits answer (at most size - 1 bytes) after the label. The first letter typed replaces the
 * old answer, Enter alone accepts it. false: Esc. */
static bool ask_text(const char *label, char *answer, size_t size)
{
    bool untouched = true;
    size_t len = strlen(answer);
    for (;;) {
        char line[LINE_SIZE] = "";
        append(line, label);
        append(line, answer);
        append(line, "_    (Enter = OK, Esc = cancel)");
        view_draw(name, line);
        uint32_t key = (uint32_t)read_key(true);
        if (key == '\n')
            return len > 0;
        if (key == KEY_ESC)
            return false;
        if (key == '\b') {
            while (len > 0 && ((uint8_t)answer[--len] & 0xC0) == 0x80)
                ;                       /* Also remove UTF-8 continuation bytes */
        } else if (key >= ' ' && key < KEY_NAV_UP) {
            char bytes[4];
            size_t n = (size_t)utf8_encode(key, bytes);
            if (untouched)
                len = 0;
            if (len + n < size) {
                memcpy(answer + len, bytes, n);
                len += n;
            }
        }
        answer[len] = '\0';
        untouched = false;
    }
}

/* Returns 'y', 'n' or KEY_ESC. */
static uint32_t ask_yes_no(const char *question)
{
    view_draw(name, question);
    for (;;) {
        uint32_t key = (uint32_t)read_key(true);
        if (key < 0x80 && key >= 'A')
            key |= 0x20;                /* Lower case */
        if (key == 'y' || key == 'n' || key == KEY_ESC)
            return key;
    }
}

/* ---- Files ---- */

/* "report" -> "report.rtf", if there is room for it. */
static void add_extension(char file[NAME_SIZE])
{
    for (const char *p = file; *p; p++)
        if (*p == '.')
            return;
    if (strlen(file) + sizeof(".rtf") <= NAME_SIZE)
        memcpy(file + strlen(file), ".rtf", sizeof(".rtf"));
}

static bool save_as(const char *new_name)
{
    if (!file_save(new_name)) {
        message = "Could not save: the name must be 8 letters + .rtf, or the disk is full, or the text too long";
        return false;
    }
    memmove(name, new_name, strlen(new_name) + 1);
    message = is_rtf_name(name) ? "Saved" : "Saved as plain text, without formatting (use .rtf to keep it)";
    return true;
}

static bool ask_and_save(void)
{
    char answer[NAME_SIZE];
    memcpy(answer, name, sizeof(answer));
    if (!ask_text("Save as: ", answer, sizeof(answer)))
        return false;
    add_extension(answer);
    if (strcmp(answer, name) != 0 && !FAILED(file_size(answer)) &&
        ask_yes_no("A file with this name exists. Replace it?  (y / n)") != 'y')
        return false;
    return save_as(answer);
}

static bool save(void)
{
    return name[0] ? save_as(name) : ask_and_save();
}

/* Before the document is given up. false: stay in it. */
static bool may_discard(void)
{
    if (!modified)
        return true;
    uint32_t answer = ask_yes_no("Save the changes first?  (y / n, Esc = go back)");
    return answer == 'n' || (answer == 'y' && save());
}

/* Opens a file; one that does not exist becomes a new document of that name. */
static void open_file(const char *file)
{
    char wanted[NAME_SIZE];
    if (strlen(file) >= sizeof(wanted)) {
        message = "The name is too long: at most 8 letters, a dot and 3 letters";
        return;
    }
    memcpy(wanted, file, strlen(file) + 1);
    if (FAILED(file_size(wanted)))
        add_extension(wanted);
    if (FAILED(file_size(wanted))) {
        doc_clear();
        message = "New document";
    } else if (!file_load(wanted)) {
        doc_clear();
        name[0] = '\0';                 /* So that saving cannot overwrite the unread file */
        message = "Could not open the file: damaged or too big";
        return;
    }
    memcpy(name, wanted, sizeof(name));
}

/* ---- Keys ---- */

static void navigate(uint32_t key)
{
    bool select = key & KEY_WITH_SHIFT, ctrl = key & KEY_WITH_CTRL;
    key &= ~(uint32_t)(KEY_WITH_SHIFT | KEY_WITH_CTRL);
    bool vertical = false;
    int to = cursor;
    switch (key) {
    case KEY_NAV_LEFT:
        if (cursor != anchor && !select)        /* Leave the selection at its left end */
            to = selection_start();
        else
            to = ctrl ? word_left(cursor) : cursor - 1;
        break;
    case KEY_NAV_RIGHT:
        if (cursor != anchor && !select)
            to = selection_end();
        else
            to = ctrl ? word_right(cursor) : cursor + 1;
        break;
    case KEY_NAV_HOME: to = ctrl ? 0 : view_line_start(); break;
    case KEY_NAV_END:  to = ctrl ? length - 1 : view_line_end(); break;
    case KEY_NAV_UP:   to = view_line_up(1); vertical = true; break;
    case KEY_NAV_DOWN: to = view_line_up(-1); vertical = true; break;
    case KEY_NAV_PAGE_UP:   to = view_line_up(PAGE_KEY_LINES); vertical = true; break;
    case KEY_NAV_PAGE_DOWN: to = view_line_up(-PAGE_KEY_LINES); vertical = true; break;
    case KEY_NAV_DELETE:
        doc_delete();
        view_forget_column();
        return;
    }
    doc_move(to, select);
    if (!vertical)
        view_forget_column();
}

static void find(void)
{
    static char wanted[FIND_SIZE];
    if (ask_text("Find: ", wanted, sizeof(wanted)))
        message = doc_find(wanted) ? "Found (Ctrl+F, Enter: the next one)" : "Not found";
}

/* Handles one key; false: quit. */
static bool handle_key(uint32_t key)
{
    bool fits = true;
    message = NULL;
    if (key >= KEY_NAV_UP) {
        navigate(key);
        return true;
    }
    view_forget_column();
    switch (key) {
    case CTRL('Q'): return !may_discard();
    case CTRL('S'): save(); break;
    case CTRL('W'): ask_and_save(); break;
    case CTRL('O'): {
        char answer[NAME_SIZE] = "";
        if (may_discard() && ask_text("Open: ", answer, sizeof(answer)))
            open_file(answer);
        break;
    }
    case CTRL('N'):
        if (may_discard()) {
            doc_clear();
            name[0] = '\0';
            message = "New document";
        }
        break;
    case CTRL('F'): find(); break;
    case CTRL('Z'): message = doc_undo() ? NULL : "Nothing to undo"; break;
    case CTRL('Y'): message = doc_redo() ? NULL : "Nothing to redo"; break;
    case CTRL('X'): doc_cut(); break;
    case CTRL('C'): doc_copy(); break;
    case CTRL('V'): fits = doc_paste(); break;
    case CTRL('A'):
        doc_move(0, false);
        doc_move(length - 1, true);
        break;
    case CTRL('B'): doc_toggle(BOLD); break;
    case CTRL('T'): doc_toggle(ITALIC); break;
    case CTRL('U'): doc_toggle(UNDERLINE); break;
    case CTRL('G'): doc_resize(1); break;
    case CTRL('K'): doc_resize(-1); break;
    case CTRL('L'): doc_align(ALIGN_LEFT); break;
    case CTRL('E'): doc_align(ALIGN_CENTER); break;
    case CTRL('R'): doc_align(ALIGN_RIGHT); break;
    case '\b':      doc_backspace(); break;
    case '\n':
    case '\t':
        fits = doc_type(key);
        break;
    default:
        if (key >= ' ')
            fits = doc_type(key > 0xFFFF ? '?' : key);
    }
    if (!fits)
        message = "The document is full";
    return true;
}

int main(const char *arg)
{
    fonts_init();
    doc_clear();
    if (arg[0])
        open_file(arg);
    view_layout();
    if (!view_draw(name, message)) {
        print("word: needs a 1024x768 screen\n");
        return 1;
    }
    /* Keys typed while the screen was being drawn are all handled before it is drawn again */
    for (;;) {
        uint32_t key = (uint32_t)read_key(true);
        do {
            if (!handle_key(key))
                return 0;
            view_layout();              /* The next key may ask where the lines are */
        } while ((key = (uint32_t)read_key(false)) != 0);
        view_draw(name, message);
    }
}
