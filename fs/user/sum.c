#include <stdio.h>

/* Reads two numbers from the keyboard and prints their sum. */
int main()
{
    char line[32];
    printf("First number: ");
    readline(line, 32);
    int a = atoi(line);
    printf("Second number: ");
    readline(line, 32);
    int b = atoi(line);
    printf("%d + %d = %d\n", a, b, a + b);
    return 0;
}
