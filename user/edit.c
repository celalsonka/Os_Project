/*
 * edit.c — A line editor: "edit <file>". Modelled on the classic Unix "ed".
 *
 * The file is read whole, split into lines, edited, and written back whole (file_read /
 * file_write). Lines live in a fixed-size array (programs have no heap); inserting and
 * deleting a line is moving the lines below it (memmove).
 *
 *   p          print all lines (numbered)     i [n]  insert before line n (default: at the end)
 *   c <n>      change line n                  d <n>  delete line n
 *   w          write the file                 q      quit  (q! quits without saving)
 * In insert mode a line containing only "." ends the input.
 */
#include "ulib.h"

#define MAX_LINES 400
#define LINE_LEN  128

static char lines[MAX_LINES][LINE_LEN];
static int line_count;
static bool modified;
static char file[MAX_LINES * LINE_LEN];

static void load(const char *name)
{
    long size = file_read(name, file, sizeof(file) - 1);
    if (FAILED(size)) {
        print("New file: ");
        print(name);
        print("\n");
        return;
    }
    int column = 0;
    for (long i = 0; i < size && line_count < MAX_LINES; i++) {
        if (file[i] == '\n') {
            line_count++;
            column = 0;
        } else if (column < LINE_LEN - 1) {     /* Over-long lines are cut */
            lines[line_count][column++] = file[i];
        }
    }
    if (column > 0 && line_count < MAX_LINES)   /* Last line without a final '\n' */
        line_count++;
    print_number(line_count);
    print(" lines\n");
}

static void save(const char *name)
{
    size_t size = 0;
    for (int i = 0; i < line_count; i++) {
        size_t len = strlen(lines[i]);
        memcpy(file + size, lines[i], len);
        size += len;
        file[size++] = '\n';
    }
    if (FAILED(file_write(name, file, size))) {
        print("Cannot write (bad 8.3 name, disk full, or no user disk)\n");
        return;
    }
    modified = false;
    print("Written: ");
    print_number((long)size);
    print(" bytes\n");
}

static void print_lines(void)
{
    for (int i = 0; i < line_count; i++) {
        print_number(i + 1);
        print(i + 1 < 10 ? "  | " : " | ");
        print(lines[i]);
        print("\n");
    }
}

/* Inserts the lines read until "." before line index at. */
static void insert(int at)
{
    char line[LINE_LEN];
    print("(end with a line containing only .)\n");
    for (;;) {
        read_line(line, sizeof(line));
        if (strcmp(line, ".") == 0)
            return;
        if (line_count == MAX_LINES) {
            print("Too many lines\n");
            return;
        }
        memmove(lines[at + 1], lines[at], (size_t)(line_count - at) * LINE_LEN);
        memcpy(lines[at], line, LINE_LEN);
        line_count++;
        at++;
        modified = true;
    }
}

/* Line number argument of a command such as "d 12"; -1 if it is not a valid line. */
static int line_number(const char *s, int max)
{
    long n;
    while (*s == ' ')
        s++;
    return parse_number(s, &n) && n >= 1 && n <= max ? (int)n - 1 : -1;
}

int main(const char *arg)
{
    char command[LINE_LEN];
    if (arg[0] == '\0') {
        print("Usage: edit <file>\n");
        return 1;
    }
    load(arg);
    print("Type h for help.\n");
    for (;;) {
        print("edit> ");
        read_line(command, sizeof(command));
        char c = command[0];
        const char *rest = command + 1;
        if (c == 'p' && !*rest) {
            print_lines();
        } else if (c == 'i') {
            int at = *rest ? line_number(rest, line_count + 1) : line_count;
            if (at < 0)
                print("Bad line number\n");
            else
                insert(at);
        } else if (c == 'c' || c == 'd') {
            int n = line_number(rest, line_count);
            if (n < 0) {
                print("Bad line number\n");
            } else if (c == 'd') {
                memmove(lines[n], lines[n + 1], (size_t)(line_count - n - 1) * LINE_LEN);
                line_count--;
                modified = true;
            } else {
                print("Old: ");
                print(lines[n]);
                print("\nNew: ");
                read_line(lines[n], LINE_LEN);
                modified = true;
            }
        } else if (c == 'w' && !*rest) {
            save(arg);
        } else if (c == 'q' && (!*rest || strcmp(rest, "!") == 0)) {
            if (!modified || *rest)
                return 0;
            print("Unsaved changes: w to write, q! to quit anyway\n");
        } else if (c) {
            print("p print | i [n] insert | c <n> change | d <n> delete | w write | q quit\n");
        }
    }
}
