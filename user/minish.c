/*
 * minish.c — A tiny shell running in user mode: a program that starts programs.
 * The first word of a line is the program, the rest its argument; it is started with spawn
 * and waited for with wait (meanwhile the keyboard belongs to the child; Ctrl+C stops it).
 */
#include "ulib.h"

int main(const char *arg)
{
    (void)arg;
    char line[128];
    print("minish: type a program name, 'exit' to quit\n");
    for (;;) {
        print("minish> ");
        read_line(line, sizeof(line));
        if (strcmp(line, "exit") == 0)
            return 0;
        if (line[0] == '\0')
            continue;

        char *rest = line;                      /* Split the line into name and argument */
        while (*rest && *rest != ' ')
            rest++;
        if (*rest)
            *rest++ = '\0';

        long id = spawn(line, rest);
        if (FAILED(id)) {
            print("cannot start: ");
            print(line);
            print("\n");
            continue;
        }
        long code = wait(id);
        print("(exit code ");
        print_number(code);
        print(")\n");
    }
}
