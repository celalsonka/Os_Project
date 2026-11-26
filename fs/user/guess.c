#include <stdio.h>

/* Guess the number: the secret comes from the clock. */
int main()
{
    char line[32];
    int secret = uptime() % 100 + 1;
    int tries = 0;
    printf("I picked a number between 1 and 100.\n");
    while (1) {
        printf("Your guess: ");
        readline(line, 32);
        int guess = atoi(line);
        tries++;
        if (guess < secret)
            printf("Higher\n");
        else if (guess > secret)
            printf("Lower\n");
        else {
            printf("Correct! You needed %d tries.\n", tries);
            return 0;
        }
    }
}
