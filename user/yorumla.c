/*
 * yorumla.c — Küçük Türkçe programlama dilinin yorumlayıcısı: "yorumla dosya.tr"
 * (komut satırı ".tr" dosyalarını kendiliğinden bununla açar).
 *
 * Dil — her satır bir deyim, "#" sonrası yorum:
 *   yaz ifade, ifade, ...           değerleri yan yana yazar, satır sonu ekler
 *   oku ad                          klavyeden okur: sayıysa sayı, değilse metin olur
 *   ad = ifade                      atama
 *   eger ifade ise ... [degilse ...] son
 *   iken ifade ... son              koşul doğru oldukça tekrarla
 * İfadeler: tam sayı, "metin", değişken, zaman (açılıştan beri ms), ( ),
 *   - * / %   ve +  (biri metinse + birleştirir),  = <> < > <= >=,  ve, veya, degil.
 *   Doğru = sıfır olmayan sayı ya da boş olmayan metin. "eğer/değilse/değil" de yazılabilir.
 *
 * Çalışma: kaynak önce sözcüklere (token) ayrılır; sonra sözcük dizisi üzerinde doğrudan
 * çalıştırılır. İfadeler özyinelemeli iniş (recursive descent) ile, her öncelik düzeyi bir
 * fonksiyon olarak hesaplanır. Koşul yanlışsa blok eşleşen "son"a kadar atlanır; döngünün
 * sonunda koşulun başına geri dönülür. Sözdizim ağacı (AST) kurulmaz: programlarda heap yok
 * ve dil buna gerek duymayacak kadar küçük (erken BASIC yorumlayıcıları da böyle çalışırdı).
 * Kaynak: Robert Nystrom, "Crafting Interpreters" — Scanning, Parsing Expressions.
 */
#include "ulib.h"

#define SOURCE_MAX  (32 * 1024)
#define MAX_TOKENS  1024            /* ~150 bayt x 1024: .bss sınırına (256 KiB) sığar */
#define MAX_VARS    64
#define NAME_LEN    32
#define TEXT_LEN    128

enum kind {
    T_END, T_NEWLINE, T_NUMBER, T_STRING, T_NAME, T_OP,
    K_YAZ, K_OKU, K_EGER, K_ISE, K_DEGILSE, K_SON, K_IKEN, K_VE, K_VEYA, K_DEGIL, K_ZAMAN,
};

/* İki karakterli işleçler tek bir kodla saklanır */
enum { OP_LESS_EQ = 'L', OP_GREATER_EQ = 'G', OP_NOT_EQ = 'N' };

static const struct { const char *word; enum kind kind; } keywords[] = {
    { "yaz", K_YAZ }, { "oku", K_OKU }, { "eger", K_EGER }, { "eğer", K_EGER },
    { "ise", K_ISE }, { "degilse", K_DEGILSE }, { "değilse", K_DEGILSE }, { "son", K_SON },
    { "iken", K_IKEN }, { "ve", K_VE }, { "veya", K_VEYA }, { "degil", K_DEGIL },
    { "değil", K_DEGIL }, { "zaman", K_ZAMAN },
};

struct token {
    enum kind kind;
    int line;
    int op;                 /* T_OP: işleç karakteri ya da OP_* */
    long number;            /* T_NUMBER */
    char text[TEXT_LEN];    /* T_NAME, T_STRING */
};

struct value {
    bool is_text;
    long number;
    char text[TEXT_LEN];
};

static char source[SOURCE_MAX];
static struct token tokens[MAX_TOKENS];
static int token_count, pos;
static struct { char name[NAME_LEN]; struct value value; } vars[MAX_VARS];
static int var_count;
static const char *script;

static _Noreturn void fail_at(int line, const char *message)
{
    print(script);
    print(", satır ");
    print_number(line);
    print(": ");
    print(message);
    print("\n");
    exit(1);
}

static struct token *tok(void) { return &tokens[pos]; }
static _Noreturn void fail(const char *message) { fail_at(tok()->line, message); }

/* ======================= Sözcükleyici (lexer) ======================= */

static bool is_name_char(char c, bool first)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           (unsigned char)c >= 0x80 ||                  /* UTF-8 baytları: Türkçe harfler */
           (!first && c >= '0' && c <= '9');
}

static bool is_operator(char c)
{
    for (const char *op = "+-*/%()=<>,"; *op; op++)
        if (*op == c)
            return true;
    return false;
}

/* [start, end) aralığını token metnine kopyalar (sığmayanı keser). */
static void set_text(struct token *t, const char *start, const char *end)
{
    int len = (int)(end - start) < TEXT_LEN - 1 ? (int)(end - start) : TEXT_LEN - 1;
    memcpy(t->text, start, (size_t)len);
    t->text[len] = '\0';
}

static const char *lex_one(const char *p, struct token *t)
{
    if (*p >= '0' && *p <= '9') {
        t->kind = T_NUMBER;
        while (*p >= '0' && *p <= '9')
            t->number = t->number * 10 + (*p++ - '0');
    } else if (*p == '"') {
        const char *start = ++p;
        while (*p && *p != '"' && *p != '\n')
            p++;
        if (*p != '"')
            fail_at(t->line, "metin kapanmamış (\" eksik)");
        t->kind = T_STRING;
        set_text(t, start, p++);
    } else if (is_name_char(*p, true)) {
        const char *start = p;
        while (is_name_char(*p, false))
            p++;
        t->kind = T_NAME;
        set_text(t, start, p);
        for (size_t k = 0; k < sizeof(keywords) / sizeof(keywords[0]); k++)
            if (strcmp(keywords[k].word, t->text) == 0)
                t->kind = keywords[k].kind;
    } else if (is_operator(*p)) {
        t->kind = T_OP;
        t->op = *p;
        if (p[0] == '<' && p[1] == '>')
            t->op = OP_NOT_EQ;
        else if (p[1] == '=' && (p[0] == '<' || p[0] == '>'))
            t->op = p[0] == '<' ? OP_LESS_EQ : OP_GREATER_EQ;
        p += t->op == *p ? 1 : 2;
    } else {
        fail_at(t->line, "beklenmeyen karakter");
    }
    return p;
}

static void add_token(struct token t)
{
    if (token_count == MAX_TOKENS)
        fail_at(t.line, "program çok uzun");
    tokens[token_count++] = t;
}

static void lex(void)
{
    int line = 1;
    const char *p = source;
    while (*p) {
        if (*p == '#') {                    /* Yorum: satır sonuna kadar */
            while (*p && *p != '\n')
                p++;
        } else if (*p == ' ' || *p == '\t' || *p == '\r') {
            p++;
        } else {
            struct token t = { .line = line };
            if (*p == '\n') {
                t.kind = T_NEWLINE;
                line++;
                p++;
            } else {
                p = lex_one(p, &t);
            }
            add_token(t);
        }
    }
    add_token((struct token){ .kind = T_NEWLINE, .line = line });
    add_token((struct token){ .kind = T_END, .line = line });
}

/* ======================= Değerler ve değişkenler ======================= */

static struct value number_value(long n)
{
    return (struct value){ .number = n };
}

static struct value text_value(const char *s)
{
    struct value v = { .is_text = true };
    size_t len = strlen(s) < TEXT_LEN - 1 ? strlen(s) : TEXT_LEN - 1;
    memcpy(v.text, s, len);
    return v;
}

/* Değerin metin halini out'a yazar (out en az TEXT_LEN bayt). */
static void to_text(const struct value *v, char *out)
{
    if (v->is_text) {
        memcpy(out, v->text, TEXT_LEN);
        return;
    }
    char digits[21];
    int i = sizeof(digits);
    unsigned long n = v->number < 0 ? 0 - (unsigned long)v->number : (unsigned long)v->number;
    digits[--i] = '\0';
    do {
        digits[--i] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    if (v->number < 0)
        digits[--i] = '-';
    memcpy(out, digits + i, sizeof(digits) - (size_t)i);
}

static bool truthy(const struct value *v)
{
    return v->is_text ? v->text[0] != '\0' : v->number != 0;
}

static long as_number(const struct value *v)
{
    if (v->is_text)
        fail("burada sayı bekleniyordu");
    return v->number;
}

static struct value *find_var(const char *name)
{
    for (int i = 0; i < var_count; i++)
        if (strcmp(vars[i].name, name) == 0)
            return &vars[i].value;
    return NULL;
}

static void set_var(const char *name, struct value v)
{
    struct value *slot = find_var(name);
    if (!slot) {
        if (var_count == MAX_VARS || strlen(name) >= NAME_LEN)
            fail("çok fazla değişken ya da çok uzun ad");
        memcpy(vars[var_count].name, name, strlen(name) + 1);
        slot = &vars[var_count++].value;
    }
    *slot = v;
}

/* ======================= İfadeler (özyinelemeli iniş) =======================
 * Öncelik, düşükten yükseğe: veya < ve < degil < karşılaştırma < + - < * / % < tekli - */

static bool at_op(int op)
{
    return tok()->kind == T_OP && tok()->op == op;
}

static struct value expression(void);

static struct value primary(void)
{
    struct token *t = tok();
    pos++;
    switch (t->kind) {
    case T_NUMBER:
        return number_value(t->number);
    case T_STRING:
        return text_value(t->text);
    case K_ZAMAN:
        return number_value(uptime());
    case T_NAME: {
        struct value *v = find_var(t->text);
        if (!v)
            fail("tanımsız değişken");
        return *v;
    }
    default:
        if (t->kind == T_OP && t->op == '(') {
            struct value v = expression();
            if (!at_op(')'))
                fail("')' bekleniyordu");
            pos++;
            return v;
        }
        pos--;
        fail("ifade bekleniyordu");
    }
}

static struct value unary(void)
{
    if (at_op('-')) {
        pos++;
        struct value v = unary();
        return number_value(-as_number(&v));
    }
    return primary();
}

static struct value product(void)
{
    struct value left = unary();
    while (at_op('*') || at_op('/') || at_op('%')) {
        int op = tok()->op;
        pos++;
        struct value right = unary();
        long a = as_number(&left), b = as_number(&right);
        if (op != '*' && b == 0)
            fail("sıfıra bölme");
        left = number_value(op == '*' ? a * b : op == '/' ? a / b : a % b);
    }
    return left;
}

static struct value sum(void)
{
    struct value left = product();
    while (at_op('+') || at_op('-')) {
        int op = tok()->op;
        pos++;
        struct value right = product();
        if (op == '+' && (left.is_text || right.is_text)) {     /* Metin birleştirme */
            char a[TEXT_LEN], b[TEXT_LEN];
            to_text(&left, a);
            to_text(&right, b);
            size_t la = strlen(a), lb = strlen(b);
            if (la + lb >= TEXT_LEN)
                lb = TEXT_LEN - 1 - la;
            memcpy(a + la, b, lb);
            a[la + lb] = '\0';
            left = text_value(a);
        } else {
            long x = as_number(&left), y = as_number(&right);
            left = number_value(op == '+' ? x + y : x - y);
        }
    }
    return left;
}

static bool is_comparison(int op)
{
    return op == '=' || op == '<' || op == '>' || op == OP_LESS_EQ || op == OP_GREATER_EQ ||
           op == OP_NOT_EQ;
}

static struct value comparison(void)
{
    struct value left = sum();
    if (tok()->kind != T_OP || !is_comparison(tok()->op))
        return left;
    int op = tok()->op;
    pos++;
    struct value right = sum();
    long diff;
    if (left.is_text && right.is_text) {
        if (op != '=' && op != OP_NOT_EQ)
            fail("metinler yalnızca = ve <> ile karşılaştırılır");
        diff = strcmp(left.text, right.text);
    } else {
        diff = as_number(&left) - as_number(&right);
    }
    bool result = op == '=' ? diff == 0 : op == OP_NOT_EQ ? diff != 0 : op == '<' ? diff < 0 :
                  op == '>' ? diff > 0 : op == OP_LESS_EQ ? diff <= 0 : diff >= 0;
    return number_value(result);
}

static struct value negation(void)
{
    if (tok()->kind == K_DEGIL) {
        pos++;
        struct value v = negation();
        return number_value(!truthy(&v));
    }
    return comparison();
}

static struct value conjunction(void)
{
    struct value left = negation();
    while (tok()->kind == K_VE) {
        pos++;
        struct value right = negation();
        left = number_value(truthy(&left) && truthy(&right));
    }
    return left;
}

static struct value expression(void)
{
    struct value left = conjunction();
    while (tok()->kind == K_VEYA) {
        pos++;
        struct value right = conjunction();
        left = number_value(truthy(&left) || truthy(&right));
    }
    return left;
}

/* ======================= Deyimler ======================= */

static void statement(void);

static void end_of_line(void)
{
    if (tok()->kind == T_NEWLINE)
        pos++;
    else if (tok()->kind != T_END)
        fail("satır sonu bekleniyordu");
}

static void expect(enum kind kind, const char *message)
{
    if (tok()->kind != kind)
        fail(message);
    pos++;
}

/* Bloğu "degilse", "son" ya da dosya sonuna kadar çalıştırır. */
static void run_block(void)
{
    while (tok()->kind != K_DEGILSE && tok()->kind != K_SON && tok()->kind != T_END)
        statement();
}

/* Bloğu çalıştırmadan, aynı düzeydeki "degilse" ya da "son"a kadar atlar. */
static void skip_block(void)
{
    for (int depth = 0;; pos++) {
        enum kind k = tok()->kind;
        if (k == T_END)
            return;
        if (k == K_EGER || k == K_IKEN)
            depth++;
        else if (k == K_SON && depth-- == 0)
            return;
        else if (k == K_DEGILSE && depth == 0)
            return;
    }
}

static void if_statement(void)
{
    struct value cond = expression();
    expect(K_ISE, "'ise' bekleniyordu");
    end_of_line();
    if (truthy(&cond)) {
        run_block();
        if (tok()->kind == K_DEGILSE) {
            pos++;
            end_of_line();
            skip_block();
        }
    } else {
        skip_block();
        if (tok()->kind == K_DEGILSE) {
            pos++;
            end_of_line();
            run_block();
        }
    }
    expect(K_SON, "'son' bekleniyordu");
}

static void while_statement(void)
{
    int condition = pos;
    for (;;) {
        pos = condition;
        struct value cond = expression();
        end_of_line();
        if (!truthy(&cond)) {
            skip_block();
            break;
        }
        run_block();
        if (tok()->kind != K_SON)
            fail("'son' bekleniyordu");
    }
    expect(K_SON, "'son' bekleniyordu");
}

static void print_statement(void)
{
    char out[4 * TEXT_LEN], part[TEXT_LEN];
    size_t len = 0;
    for (;;) {
        struct value v = expression();
        to_text(&v, part);
        size_t n = strlen(part);
        if (len + n < sizeof(out) - 1) {
            memcpy(out + len, part, n);
            len += n;
        }
        if (!at_op(','))
            break;
        pos++;
    }
    out[len++] = '\n';
    write(out, len);
}

static void read_statement(void)
{
    if (tok()->kind != T_NAME)
        fail("'oku'dan sonra değişken adı bekleniyordu");
    const char *name = tok()->text;
    pos++;
    char line[TEXT_LEN];
    long number;
    read_line(line, sizeof(line));
    set_var(name, parse_number(line, &number) ? number_value(number) : text_value(line));
}

static void statement(void)
{
    struct token *t = tok();
    pos++;
    switch (t->kind) {
    case T_NEWLINE:
        return;
    case K_YAZ:
        print_statement();
        break;
    case K_OKU:
        read_statement();
        break;
    case K_EGER:
        if_statement();
        break;
    case K_IKEN:
        while_statement();
        break;
    case T_NAME:
        if (!at_op('='))
            fail("'=' bekleniyordu (atama: ad = ifade)");
        pos++;
        set_var(t->text, expression());
        break;
    default:
        pos--;
        fail("deyim bekleniyordu (yaz, oku, eger, iken ya da atama)");
    }
    end_of_line();
}

int main(const char *arg)
{
    script = arg;
    if (arg[0] == '\0') {
        print("Kullanım: yorumla <dosya.tr>\n");
        return 1;
    }
    long size = file_read(arg, source, sizeof(source) - 1);
    if (FAILED(size)) {
        print("Dosya okunamadı: ");
        print(arg);
        print("\n");
        return 1;
    }
    source[size] = '\0';
    lex();
    while (tok()->kind != T_END) {
        if (tok()->kind == K_SON || tok()->kind == K_DEGILSE || tok()->kind == K_ISE)
            fail("eşi olmayan 'son', 'degilse' ya da 'ise'");
        statement();
    }
    return 0;
}
