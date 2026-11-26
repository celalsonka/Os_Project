#include <stdio.h>

/* Compiled inside the OS by cc. Run it with:  welcome.c */
int main()
{
    printf("Welcome! This program was compiled inside the OS.\n");
    printf("My task number is %d, the system has been up for %d ms.\n", getpid(), uptime());
    return 0;
}
