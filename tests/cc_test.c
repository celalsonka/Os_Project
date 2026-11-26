/*
 * cc_test.c — Regression test for the OS's C compiler (user/cc.c).
 * Compiled by cc and run on the host by tests/run_cc_test.sh; every check prints its name
 * on failure and the program ends with "cc_test: N/N passed".
 */

int passed, failed;

int check(int ok, char *name)
{
    if (ok)
        passed++;
    else {
        failed++;
        printf("FAIL: %s\n", name);
    }
    return ok;
}

int counter;
int global_init = -42;
char *global_text = "text";
char global_array[] = "abc";
int matrix[3][4];

int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
int add3(int a, int b, int c) { return a + b * 10 + c * 100; }
int later(int x);                               /* Prototype: defined below */
int side_effect() { counter++; return 1; }
void set_through(int *p, int value) { *p = value; }

int sum_varargs(int count, ...)
{
    int *arg = &count;
    int total = 0;
    for (int i = 1; i <= count; i++)
        total += arg[i];
    return total;
}

int main()
{
    /* Arithmetic and precedence; int is 64-bit */
    check(1 + 2 * 3 == 7, "precedence");
    check((1 + 2) * 3 == 9, "parentheses");
    check(-7 / 2 == -3 && -7 % 2 == -1, "signed division truncates toward zero");
    check(1 << 40 == 1099511627776, "64-bit shift");
    check((-16 >> 2) == -4, "arithmetic right shift");
    check((12 & 10) == 8 && (12 | 3) == 15 && (12 ^ 10) == 6 && ~0 == -1, "bitwise");
    check(10 > 3 && 3 < 10 && 3 <= 3 && 4 >= 5 == 0 && 3 != 4, "comparisons");

    /* Logical operators short-circuit */
    counter = 0;
    check((0 && side_effect()) == 0 && counter == 0, "&& short circuit");
    check((1 || side_effect()) == 1 && counter == 0, "|| short circuit");
    check((1 && side_effect()) == 1 && counter == 1, "&& evaluates right side");
    check(!0 == 1 && !5 == 0, "logical not");
    check((5 > 3 ? 10 : 20) == 10, "conditional operator");

    /* Assignment operators and increments */
    int x = 5;
    x += 3;
    x -= 1;
    x *= 4;
    x /= 2;
    x %= 5;
    check(x == 4, "compound assignment");
    int y = x++;
    check(y == 4 && x == 5, "postfix ++");
    check(++x == 6 && --x == 5 && x-- == 5 && x == 4, "prefix and postfix");

    /* Functions */
    check(fib(15) == 610, "recursion");
    check(add3(1, 2, 3) == 321, "argument order");
    check(later(4) == 16, "prototype then definition");
    check(sum_varargs(3, 10, 20, 30) == 60, "variadic function");

    /* Pointers and arrays */
    int a[5];
    for (int i = 0; i < 5; i++)
        a[i] = i * i;
    int *p = a;
    check(*(p + 3) == 9 && p[4] == 16, "pointer arithmetic on int");
    p += 2;
    check(*p == 4 && p - a == 2, "pointer += and difference");
    check(*p++ == 4 && *p == 9, "*p++");
    set_through(&a[1], 77);
    check(a[1] == 77, "address of element");
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            matrix[i][j] = i * 10 + j;
    check(matrix[2][3] == 23 && matrix[1][0] == 10, "two-dimensional array");
    check(sizeof(int) == 8 && sizeof(char) == 1 && sizeof(a) == 40 && sizeof matrix == 96, "sizeof");

    /* Characters and strings */
    char s[8];
    s[0] = 'h';
    s[1] = 'i';
    s[2] = 0;
    check(strlen(s) == 2 && strcmp(s, "hi") == 0, "char array as string");
    char c = 200;                               /* char is signed: 200 wraps to -56 */
    check(c == -56 && (char)300 == 44, "signed char and cast");
    check("abc"[1] == 'b' && '\n' == 10 && '\\' == 92, "literals and escapes");
    char *q = s;
    check(*q == 'h' && *(q + 1) == 'i', "char pointer");

    /* Globals and initializers */
    check(global_init == -42, "negative global initializer");
    check(strcmp(global_text, "text") == 0, "global char pointer initializer");
    check(sizeof(global_array) == 4 && global_array[2] == 'c', "global char array initializer");

    /* Control flow */
    int n = 0;
    for (int i = 0; i < 10; i++) {
        if (i == 2)
            continue;
        if (i == 6)
            break;
        n += i;
    }
    check(n == 13, "for with break and continue");
    int k = 0;
    do
        k++;
    while (k < 5);
    check(k == 5, "do while");
    int w = 0;
    while (w < 100)
        w = w * 2 + 1;
    check(w == 127, "while");

    /* The library */
    check(atoi("-123") == -123, "atoi");
    char *m = malloc(16);
    strcpy(m, "heap");
    check(strcmp(m, "heap") == 0, "malloc and strcpy");

    printf("cc_test: %d/%d passed\n", passed, passed + failed);
    return failed;
}

int later(int x) { return x * x; }
