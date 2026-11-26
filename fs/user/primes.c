#include <stdio.h>

/* The sieve of Eratosthenes: arrays, nested loops and functions. */
char composite[1000];

int count_primes(int limit)
{
    int count = 0;
    for (int i = 2; i < limit; i++) {
        if (composite[i])
            continue;
        count++;
        for (int j = i * i; j < limit; j += i)
            composite[j] = 1;
    }
    return count;
}

int main()
{
    int count = count_primes(1000);
    printf("There are %d primes below 1000. The first ones:", count);
    int shown = 0;
    for (int i = 2; shown < 10; i++) {
        if (!composite[i]) {
            printf(" %d", i);
            shown++;
        }
    }
    printf("\n");
    return 0;
}
