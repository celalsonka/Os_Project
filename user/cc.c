/*
 * cc.c — A small C compiler that runs inside the OS:  cc [-r] file.c
 *
 * It compiles a subset of C straight to x86-64 machine code and writes an executable
 * (include/exe.h) named after the source file without ".c"; -r also runs it. The C library
 * of the compiled program (printf, puts, malloc ...) is itself C source, fs/system/libc.c,
 * compiled in front of every program.
 *
 * Pipeline (the same stages as chibicc, Rui Ueyama's teaching compiler):
 *   1. lexer      characters -> tokens (one token of lookahead)
 *   2. parser     tokens -> abstract syntax tree (AST); every node gets a type
 *   3. codegen    AST -> machine code, one function at a time, as a "stack machine":
 *                 every expression leaves its value in RAX; for a binary operator the right
 *                 operand is evaluated and pushed, then the left one, then they are combined
 *   4. link       calls and global addresses are patched once all sizes are known
 * There is no assembler: instructions are emitted as bytes (encodings: Intel SDM vol. 2).
 *
 * Supported C: int (64-bit, as in c4) and long, char, void, pointers, arrays (also multi-
 * dimensional), global and local variables, functions (also recursive and variadic),
 * if/else, while, do/while, for, break, continue, return, arithmetic / bitwise / logical / comparison
 * operators, ?:, = += -= *= /= %=, ++/--, &, *, [], sizeof, casts, string and character
 * literals. Not supported: struct/union/enum, float, unsigned, switch, goto, function
 * pointers, the preprocessor (lines starting with # are ignored).
 * Calling convention (ours, not System V): arguments are pushed right to left, so inside a
 * function parameter i is at [rbp + 16 + 8*i]; the result is returned in RAX; the caller
 * removes the arguments. This makes variadic functions (printf) easy to write in C.
 */
#include "ulib.h"

#define BASE        0x8000000000L       /* USER_SPACE_BASE: where programs are loaded */
#define HEADER_SIZE 16                  /* include/exe.h */
#define EXE_MAGIC   0x31455845          /* "EXE1" */
#define LIBC        "libc.c"
#define SOURCE_MAX  (64 * 1024)
#define IMAGE_MAX   (192 * 1024)        /* Header + code + data of the output */
#define DATA_MAX    (64 * 1024)
#define NODE_MAX    4096                /* Per function: the pool is reset after each one */
#define TYPE_MAX    2048
#define GLOBAL_MAX  512
#define LOCAL_MAX   256
#define FUNC_MAX    256
#define FIXUP_MAX   4096
#define ARG_MAX     16
#define LOOP_JUMPS  64
#define NAME_LEN    32

/* ================================ Errors ================================ */

static const char *file_name;
static int line;

static _Noreturn void error_at(int at, const char *message, const char *detail)
{
    print(file_name);
    print(":");
    print_number(at);
    print(": error: ");
    print(message);
    if (detail) {
        print(" '");
        print(detail);
        print("'");
    }
    print("\n");
    exit(1);
}

static _Noreturn void error(const char *message) { error_at(line, message, NULL); }

/* ================================ Lexer ================================ */

enum token_kind { TK_EOF, TK_NUM, TK_STR, TK_IDENT, TK_PUNCT };

struct token {
    enum token_kind kind;
    const char *start;          /* Text in the source buffer */
    int len;
    long value;                 /* TK_NUM (character literals too) */
    int line;
};

static char source[SOURCE_MAX];
static const char *cursor;
static struct token tok;        /* The current token */

static bool starts_with(const char *s, const char *prefix)
{
    while (*prefix)
        if (*s++ != *prefix++)
            return false;
    return true;
}

static bool is_ident_char(char c, bool first)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           (!first && c >= '0' && c <= '9');
}

/* Decodes the escape sequence after a backslash and advances *p past it. */
static char read_escape(const char **p)
{
    char c = *(*p)++;
    switch (c) {
    case 'n': return '\n';
    case 't': return '\t';
    case 'r': return '\r';
    case '0': return '\0';
    default:  return c;         /* \\ \' \" */
    }
}

static void skip_space_and_comments(void)
{
    for (;;) {
        char c = *cursor;
        if (c == '\n') {
            line++;
            cursor++;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            cursor++;
        } else if (c == '#' || (c == '/' && cursor[1] == '/')) {    /* # lines are ignored */
            while (*cursor && *cursor != '\n')
                cursor++;
        } else if (c == '/' && cursor[1] == '*') {
            for (cursor += 2; *cursor && !(cursor[0] == '*' && cursor[1] == '/'); cursor++)
                if (*cursor == '\n')
                    line++;
            if (!*cursor)
                error("unterminated comment");
            cursor += 2;
        } else {
            return;
        }
    }
}

static const char *const punctuators[] = {
    "...", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "<<", ">>",
};

static int number_digit(char d)
{
    return d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 :
           d >= 'A' && d <= 'F' ? d - 'A' + 10 : 99;
}

static struct token lex(void)
{
    skip_space_and_comments();
    struct token t = { .start = cursor, .line = line };
    char c = *cursor;
    if (c == '\0') {
        t.kind = TK_EOF;
    } else if (c >= '0' && c <= '9') {
        t.kind = TK_NUM;
        int base = 10;
        if (c == '0' && (cursor[1] == 'x' || cursor[1] == 'X')) {
            base = 16;
            cursor += 2;
        }
        for (; number_digit(*cursor) < base; cursor++)
            t.value = t.value * base + number_digit(*cursor);
        while (*cursor == 'L' || *cursor == 'l')    /* 10L */
            cursor++;
    } else if (c == '\'') {
        t.kind = TK_NUM;
        cursor++;
        if (*cursor == '\\') {
            cursor++;
            t.value = read_escape(&cursor);
        } else {
            t.value = (unsigned char)*cursor++;
        }
        if (*cursor++ != '\'')
            error("unterminated character literal");
    } else if (c == '"') {
        t.kind = TK_STR;
        for (cursor++; *cursor != '"'; cursor++) {
            if (*cursor == '\0' || *cursor == '\n')
                error("unterminated string");
            if (*cursor == '\\')
                cursor++;
        }
        cursor++;
    } else if (is_ident_char(c, true)) {
        t.kind = TK_IDENT;
        while (is_ident_char(*cursor, false))
            cursor++;
    } else {
        t.kind = TK_PUNCT;
        cursor++;                               /* Single character unless a longer one matches */
        for (size_t i = 0; i < sizeof(punctuators) / sizeof(punctuators[0]); i++) {
            if (starts_with(t.start, punctuators[i])) {
                cursor = t.start + strlen(punctuators[i]);
                break;
            }
        }
    }
    t.len = (int)(cursor - t.start);
    return t;
}

static void next(void) { tok = lex(); }

/* The token after the current one, without consuming anything. */
static struct token peek(void)
{
    const char *saved_cursor = cursor;
    int saved_line = line;
    struct token t = lex();
    cursor = saved_cursor;
    line = saved_line;
    return t;
}

static bool token_is(const struct token *t, const char *s)
{
    return (t->kind == TK_PUNCT || t->kind == TK_IDENT) && (int)strlen(s) == t->len &&
           starts_with(t->start, s);
}

static bool is(const char *s) { return token_is(&tok, s); }

static bool consume(const char *s)
{
    if (!is(s))
        return false;
    next();
    return true;
}

static void expect(const char *s)
{
    if (!consume(s))
        error_at(tok.line, "expected", s);
}

/* Copies the current identifier into name (NAME_LEN bytes) and consumes it. */
static void expect_ident(char *name)
{
    if (tok.kind != TK_IDENT || tok.len >= NAME_LEN)
        error_at(tok.line, "expected a name", NULL);
    memcpy(name, tok.start, (size_t)tok.len);
    name[tok.len] = '\0';
    next();
}

/* ================================ Types ================================ */

enum type_kind { TY_VOID, TY_CHAR, TY_INT, TY_PTR, TY_ARRAY };

struct type {
    enum type_kind kind;
    long size;
    struct type *base;          /* TY_PTR, TY_ARRAY: the pointed-to / element type */
};

static struct type ty_void = { TY_VOID, 1, NULL };     /* size 1: void* arithmetic as GNU C */
static struct type ty_char = { TY_CHAR, 1, NULL };
static struct type ty_int = { TY_INT, 8, NULL };
static struct type types[TYPE_MAX];
static int type_count;

static struct type *new_type(enum type_kind kind, long size, struct type *base)
{
    if (type_count == TYPE_MAX)
        error("too many types");
    types[type_count] = (struct type){ kind, size, base };
    return &types[type_count++];
}

static struct type *pointer_to(struct type *base) { return new_type(TY_PTR, 8, base); }
static struct type *array_of(struct type *base, long n) { return new_type(TY_ARRAY, base->size * n, base); }
static bool is_integer(const struct type *t) { return t->kind == TY_CHAR || t->kind == TY_INT; }
static bool has_base(const struct type *t) { return t->kind == TY_PTR || t->kind == TY_ARRAY; }

/* ============================== Symbols ============================== */

enum section { SEC_DATA, SEC_BSS };

struct var {
    char name[NAME_LEN];
    struct type *type;
    bool local;
    long offset;                /* Locals: from rbp; globals: within their section */
    enum section section;
    int depth;                  /* Block nesting level of a local */
};

struct func {
    char name[NAME_LEN];
    struct type *ret;
    int params;                 /* -1 if not known yet (called before its declaration) */
    bool variadic, defined;
    long offset;                /* In the code */
    int line;                   /* Where it was first used */
};

static struct var globals[GLOBAL_MAX], locals[LOCAL_MAX];
static struct func funcs[FUNC_MAX];
static int global_count, local_count, func_count, depth;
static long frame_size;                     /* Bytes of locals in the current function */
static struct func *current_func;

static struct var *find_var(const char *name)
{
    for (int i = local_count - 1; i >= 0; i--)
        if (strcmp(locals[i].name, name) == 0)
            return &locals[i];
    for (int i = 0; i < global_count; i++)
        if (strcmp(globals[i].name, name) == 0)
            return &globals[i];
    return NULL;
}

static struct func *find_func(const char *name)
{
    for (int i = 0; i < func_count; i++)
        if (strcmp(funcs[i].name, name) == 0)
            return &funcs[i];
    if (func_count == FUNC_MAX)
        error("too many functions");
    struct func *f = &funcs[func_count++];
    memcpy(f->name, name, strlen(name) + 1);
    f->ret = &ty_int;                           /* Implicit declaration, as in old C */
    f->params = -1;
    f->line = line;
    return f;
}

/* ============================ Output buffers ============================ */

static unsigned char image[IMAGE_MAX];      /* Header followed by code */
static unsigned char data[DATA_MAX];
static long code_len = HEADER_SIZE, data_len, bss_len;

enum fixup_kind { FIX_CODE_ADDR, FIX_DATA_ADDR, FIX_CALL };

struct fixup {
    enum fixup_kind kind;
    long at;                    /* Where to patch (code or data offset) */
    enum section section;       /* Address fixups: section of the target */
    long target;                /* Offset in that section, or function index */
};

static struct fixup fixups[FIXUP_MAX];
static int fixup_count;

static void add_fixup(enum fixup_kind kind, long at, enum section section, long target)
{
    if (fixup_count == FIXUP_MAX)
        error("program too large (fixups)");
    fixups[fixup_count++] = (struct fixup){ kind, at, section, target };
}

static void emit(const char *bytes, int n)
{
    if (code_len + n > IMAGE_MAX)
        error("program too large (code)");
    memcpy(image + code_len, bytes, (size_t)n);
    code_len += n;
}

/* Only for string literals: sizeof of a pointer (e.g. "a ? x : y") would be wrong. */
#define EMIT(bytes) emit("" bytes, sizeof(bytes) - 1)

static void emit32(long value)
{
    char b[4] = { (char)value, (char)(value >> 8), (char)(value >> 16), (char)(value >> 24) };
    emit(b, 4);
}

static void emit64(long value)
{
    emit32(value);
    emit32(value >> 32);
}

/* Reserves n bytes in the data section (8-byte aligned) and returns their offset. */
static long reserve_data(long n)
{
    data_len = (data_len + 7) & ~7L;
    if (data_len + n > DATA_MAX)
        error("program too large (data)");
    long at = data_len;
    data_len += n;
    return at;
}

static long reserve_bss(long n)
{
    bss_len = (bss_len + 7) & ~7L;
    long at = bss_len;
    bss_len += n;
    return at;
}

/* ================================== AST ================================== */

enum node_kind {
    N_NUM, N_VAR, N_STR,
    N_ADD, N_SUB, N_MUL, N_DIV, N_MOD, N_BITAND, N_BITOR, N_BITXOR, N_SHL, N_SHR,
    N_EQ, N_NE, N_LT, N_LE,                     /* binary operators: lhs op rhs */
    N_LOGAND, N_LOGOR, N_NOT, N_BITNOT, N_NEG, N_ADDR, N_DEREF, N_CAST,
    N_ASSIGN, N_OPASSIGN, N_POSTINC, N_COND, N_CALL, N_SYSCALL,
    N_RETURN, N_IF, N_FOR, N_DO, N_BLOCK, N_EXPR, N_BREAK, N_CONTINUE,
};

struct node {
    enum node_kind kind;
    enum node_kind op;          /* N_OPASSIGN: the operator */
    int line;
    struct type *type;
    struct node *lhs, *rhs;
    struct node *cond, *then, *els, *init, *inc;    /* if / for / ?: */
    struct node *body, *next;   /* N_BLOCK children; argument and statement lists */
    struct var *var;
    struct func *func;
    long value;                 /* N_NUM; N_POSTINC: the step */
};

static struct node nodes[NODE_MAX];
static int node_count;

static struct node *new_node(enum node_kind kind)
{
    if (node_count == NODE_MAX)
        error("function too large");
    struct node *n = &nodes[node_count++];
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    n->line = tok.line;
    n->type = &ty_int;
    return n;
}

static struct node *new_num(long value)
{
    struct node *n = new_node(N_NUM);
    n->value = value;
    return n;
}

static struct node *new_unary(enum node_kind kind, struct node *lhs)
{
    struct node *n = new_node(kind);
    n->lhs = lhs;
    return n;
}

static struct node *new_binary(enum node_kind kind, struct node *lhs, struct node *rhs)
{
    struct node *n = new_node(kind);
    n->lhs = lhs;
    n->rhs = rhs;
    return n;
}

static struct node *new_var_node(struct var *v)
{
    struct node *n = new_node(N_VAR);
    n->var = v;
    n->type = v->type;
    return n;
}

/* Pointer arithmetic: p + n means "n elements after p", so n is scaled by the element size. */
static struct node *new_add(struct node *lhs, struct node *rhs)
{
    if (is_integer(lhs->type) && is_integer(rhs->type))
        return new_binary(N_ADD, lhs, rhs);
    if (has_base(lhs->type) && has_base(rhs->type))
        error("cannot add two pointers");
    if (has_base(rhs->type)) {                  /* n + p  ->  p + n */
        struct node *t = lhs;
        lhs = rhs;
        rhs = t;
    }
    struct node *n = new_binary(N_ADD, lhs, new_binary(N_MUL, rhs, new_num(lhs->type->base->size)));
    n->type = pointer_to(lhs->type->base);
    return n;
}

static struct node *new_sub(struct node *lhs, struct node *rhs)
{
    if (is_integer(lhs->type) && is_integer(rhs->type))
        return new_binary(N_SUB, lhs, rhs);
    if (has_base(lhs->type) && is_integer(rhs->type)) {
        struct node *n = new_binary(N_SUB, lhs, new_binary(N_MUL, rhs, new_num(lhs->type->base->size)));
        n->type = pointer_to(lhs->type->base);
        return n;
    }
    if (has_base(lhs->type) && has_base(rhs->type))     /* p - q: number of elements between */
        return new_binary(N_DIV, new_binary(N_SUB, lhs, rhs), new_num(lhs->type->base->size));
    error("invalid operands to -");
}

static struct node *new_deref(struct node *lhs)
{
    if (!has_base(lhs->type))
        error("cannot dereference a non-pointer");
    if (lhs->type->base->kind == TY_VOID)
        error("cannot dereference a void pointer");
    struct node *n = new_unary(N_DEREF, lhs);
    n->type = lhs->type->base;
    return n;
}

/* =============================== Parser =============================== */

static struct node *expression(void);
static struct node *assignment(void);
static struct node *cast(void);
static struct node *statement(void);

static bool is_typename(const struct token *t)
{
    return token_is(t, "int") || token_is(t, "long") || token_is(t, "char") ||
           token_is(t, "void") || token_is(t, "const");
}

static struct type *type_specifier(void)
{
    while (consume("const"))
        ;
    struct type *t = consume("char") ? &ty_char : consume("void") ? &ty_void : NULL;
    if (!t) {
        if (!consume("int") && !consume("long"))
            error_at(tok.line, "expected a type", NULL);
        consume("long");                        /* "long long" */
        consume("int");                         /* "long int" */
        t = &ty_int;
    }
    while (consume("const"))
        ;
    return t;
}

/* declarator = "*"* name? ("[" number? "]")*
 * name may be NULL where no name is allowed (casts); otherwise it is set to "" if absent
 * (prototype parameters) and the caller decides whether that is an error. */
static struct type *declarator(struct type *t, char *name)
{
    while (consume("*")) {
        t = pointer_to(t);
        consume("const");
    }
    if (name && tok.kind == TK_IDENT)
        expect_ident(name);
    else if (name)
        name[0] = '\0';
    long dims[8];
    int count = 0;
    while (consume("[")) {
        if (count == 8)
            error("too many array dimensions");
        dims[count++] = tok.kind == TK_NUM ? tok.value : 0;     /* 0: size from initializer */
        if (tok.kind == TK_NUM)
            next();
        expect("]");
    }
    while (count > 0)                           /* int a[2][3]: array of 2 arrays of 3 ints */
        t = array_of(t, dims[--count]);
    return t;
}

static struct var *add_local(const char *name, struct type *t)
{
    if (local_count == LOCAL_MAX)
        error("too many local variables");
    struct var *v = &locals[local_count++];
    memcpy(v->name, name, strlen(name) + 1);
    v->type = t;
    v->local = true;
    v->depth = depth;
    frame_size = (frame_size + t->size + 7) & ~7L;
    v->offset = -frame_size;
    return v;
}

static struct var *add_global(const char *name, struct type *t)
{
    if (global_count == GLOBAL_MAX)
        error("too many global variables");
    struct var *v = &globals[global_count++];
    memcpy(v->name, name, strlen(name) + 1);
    v->type = t;
    return v;
}

/* Copies the current string literal (escapes decoded, '\0' added) into the data section;
 * returns its offset; *length receives its size including the '\0'. */
static long string_literal(long *length)
{
    char text[512];
    int n = 0;
    for (const char *p = tok.start + 1; *p != '"';) {
        if (n == (int)sizeof(text) - 1)
            error("string too long");
        text[n++] = *p == '\\' ? (p++, read_escape(&p)) : *p++;
    }
    text[n++] = '\0';
    next();
    long at = reserve_data(n);
    memcpy(data + at, text, (size_t)n);
    *length = n;
    return at;
}

/* primary = "(" expr ")" | number | string | name | name "(" arguments ")" */
static struct node *primary(void)
{
    if (consume("(")) {
        struct node *n = expression();
        expect(")");
        return n;
    }
    if (tok.kind == TK_NUM) {
        struct node *n = new_num(tok.value);
        next();
        return n;
    }
    if (tok.kind == TK_STR) {
        struct node *n = new_node(N_STR);
        long length;
        n->value = string_literal(&length);
        n->type = array_of(&ty_char, length);
        return n;
    }
    int at = tok.line;
    char name[NAME_LEN];
    expect_ident(name);
    if (consume("(")) {
        bool syscall = strcmp(name, "__syscall") == 0;
        struct node *n = new_node(syscall ? N_SYSCALL : N_CALL), **last = &n->next;
        int count = 0;
        while (!consume(")")) {
            if (count++ > 0)
                expect(",");
            *last = assignment();
            last = &(*last)->next;
        }
        if (count > ARG_MAX || (syscall && count != 4))
            error_at(at, syscall ? "__syscall takes 4 arguments" : "too many arguments", NULL);
        if (!syscall) {
            n->func = find_func(name);
            n->type = n->func->ret;
            if (n->func->params >= 0 && (count < n->func->params || (count > n->func->params && !n->func->variadic)))
                error_at(at, "wrong number of arguments to", name);
        }
        n->value = count;
        return n;
    }
    struct var *v = find_var(name);
    if (!v)
        error_at(at, "undeclared variable", name);
    return new_var_node(v);
}

/* postfix = primary ("[" expr "]" | "++" | "--")* */
static struct node *postfix(void)
{
    struct node *n = primary();
    for (;;) {
        if (consume("[")) {
            struct node *index = expression();
            expect("]");
            n = new_deref(new_add(n, index));
        } else if (is("++") || is("--")) {
            struct node *inc = new_unary(N_POSTINC, n);
            inc->value = is("++") ? 1 : -1;
            inc->type = n->type;
            next();
            n = inc;
        } else {
            return n;
        }
    }
}

/* x += y as a single node, so that x is evaluated only once. */
static struct node *new_opassign(enum node_kind op, struct node *lhs, struct node *rhs)
{
    if (has_base(lhs->type) && (op == N_ADD || op == N_SUB))
        rhs = new_binary(N_MUL, rhs, new_num(lhs->type->base->size));
    struct node *n = new_binary(N_OPASSIGN, lhs, rhs);
    n->op = op;
    n->type = lhs->type;
    return n;
}

static struct node *unary(void)
{
    if (consume("+"))
        return cast();
    if (consume("-"))
        return new_unary(N_NEG, cast());
    if (consume("!"))
        return new_unary(N_NOT, cast());
    if (consume("~"))
        return new_unary(N_BITNOT, cast());
    if (consume("*"))
        return new_deref(cast());
    if (consume("&")) {
        struct node *operand = cast();
        struct node *n = new_unary(N_ADDR, operand);
        n->type = pointer_to(operand->type->kind == TY_ARRAY ? operand->type->base : operand->type);
        return n;
    }
    if (is("++") || is("--")) {                 /* ++x is x += 1 */
        enum node_kind op = is("++") ? N_ADD : N_SUB;
        next();
        return new_opassign(op, unary(), new_num(1));
    }
    if (consume("sizeof")) {
        struct token after = peek();
        if (is("(") && is_typename(&after)) {   /* sizeof(type) */
            next();
            struct type *t = declarator(type_specifier(), NULL);
            expect(")");
            return new_num(t->size);
        }
        return new_num(unary()->type->size);    /* sizeof expr: only its type is used */
    }
    return postfix();
}

/* cast = "(" type ")" cast | unary */
static struct node *cast(void)
{
    if (is("(")) {
        struct token after = peek();
        if (is_typename(&after)) {
            next();
            struct type *t = declarator(type_specifier(), NULL);
            expect(")");
            struct node *n = new_unary(N_CAST, cast());
            n->type = t;
            return n;
        }
    }
    return unary();
}

/* One precedence level of left-associative binary operators. */
struct binary_op { const char *token; enum node_kind kind; };

static struct node *binary_level(int level);

static const struct binary_op levels[][4] = {
    { { "|", N_BITOR } },
    { { "^", N_BITXOR } },
    { { "&", N_BITAND } },
    { { "==", N_EQ }, { "!=", N_NE } },
    { { "<", N_LT }, { "<=", N_LE }, { ">", N_LT }, { ">=", N_LE } },   /* > and >= swap sides */
    { { "<<", N_SHL }, { ">>", N_SHR } },
    { { "+", N_ADD }, { "-", N_SUB } },
    { { "*", N_MUL }, { "/", N_DIV }, { "%", N_MOD } },
};
#define LEVEL_COUNT (int)(sizeof(levels) / sizeof(levels[0]))

static struct node *binary_level(int level)
{
    if (level == LEVEL_COUNT)
        return cast();
    struct node *n = binary_level(level + 1);
    for (;;) {
        const struct binary_op *op = NULL;
        for (int i = 0; i < 4 && levels[level][i].token; i++)
            if (is(levels[level][i].token))
                op = &levels[level][i];
        if (!op)
            return n;
        bool swap = strcmp(op->token, ">") == 0 || strcmp(op->token, ">=") == 0;   /* not ">>" */
        next();
        struct node *rhs = binary_level(level + 1);
        if (op->kind == N_ADD)
            n = new_add(n, rhs);
        else if (op->kind == N_SUB)
            n = new_sub(n, rhs);
        else
            n = swap ? new_binary(op->kind, rhs, n) : new_binary(op->kind, n, rhs);
    }
}

static struct node *logical_and(void)
{
    struct node *n = binary_level(0);
    while (consume("&&"))
        n = new_binary(N_LOGAND, n, binary_level(0));
    return n;
}

static struct node *logical_or(void)
{
    struct node *n = logical_and();
    while (consume("||"))
        n = new_binary(N_LOGOR, n, logical_and());
    return n;
}

static struct node *conditional(void)
{
    struct node *cond = logical_or();
    if (!consume("?"))
        return cond;
    struct node *n = new_node(N_COND);
    n->cond = cond;
    n->then = expression();
    expect(":");
    n->els = conditional();
    n->type = n->then->type;
    return n;
}

static struct node *assignment(void)
{
    struct node *n = conditional();
    static const struct binary_op ops[] = {
        { "+=", N_ADD }, { "-=", N_SUB }, { "*=", N_MUL }, { "/=", N_DIV }, { "%=", N_MOD },
    };
    if (consume("=")) {
        struct node *a = new_binary(N_ASSIGN, n, assignment());
        a->type = n->type;
        return a;
    }
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (consume(ops[i].token))
            return new_opassign(ops[i].kind, n, assignment());
    return n;
}

static struct node *expression(void) { return assignment(); }

/* Local declaration: "int a = 1, *p, b[10];" becomes a block of assignments. */
static struct node *declaration(void)
{
    struct type *base = type_specifier();
    struct node *block = new_node(N_BLOCK), **last = &block->body;
    do {
        char name[NAME_LEN];
        struct type *t = declarator(base, name);
        if (!name[0])
            error_at(tok.line, "expected a name", NULL);
        if (t->kind == TY_VOID)
            error("variable declared void");
        if (t->size == 0)
            error("array size missing");
        struct var *v = add_local(name, t);
        if (consume("=")) {
            if (t->kind == TY_ARRAY)
                error("local arrays cannot be initialized (assign the elements)");
            struct node *a = new_binary(N_ASSIGN, new_var_node(v), assignment());
            *last = new_unary(N_EXPR, a);
            last = &(*last)->next;
        }
    } while (consume(","));
    expect(";");
    return block;
}

static struct node *compound_statement(void)
{
    struct node *block = new_node(N_BLOCK), **last = &block->body;
    depth++;
    while (!consume("}")) {
        if (tok.kind == TK_EOF)
            error("missing '}'");
        *last = is_typename(&tok) ? declaration() : statement();
        last = &(*last)->next;
    }
    while (local_count > 0 && locals[local_count - 1].depth == depth)   /* Leave the scope */
        local_count--;
    depth--;
    return block;
}

static struct node *statement(void)
{
    struct node *n;
    if (consume("return")) {
        n = new_node(N_RETURN);
        if (!is(";"))
            n->lhs = expression();
        expect(";");
    } else if (consume("if")) {
        n = new_node(N_IF);
        expect("(");
        n->cond = expression();
        expect(")");
        n->then = statement();
        if (consume("else"))
            n->els = statement();
    } else if (consume("while")) {              /* while (c) s  is  for (; c; ) s */
        n = new_node(N_FOR);
        expect("(");
        n->cond = expression();
        expect(")");
        n->then = statement();
    } else if (consume("do")) {                 /* do s while (c); */
        n = new_node(N_DO);
        n->then = statement();
        expect("while");
        expect("(");
        n->cond = expression();
        expect(")");
        expect(";");
    } else if (consume("for")) {
        n = new_node(N_FOR);
        expect("(");
        depth++;                                /* "for (int i ...)": i is local to the loop */
        if (is_typename(&tok)) {
            n->init = declaration();
        } else if (!consume(";")) {
            n->init = new_unary(N_EXPR, expression());
            expect(";");
        }
        if (!is(";"))
            n->cond = expression();
        expect(";");
        if (!is(")"))
            n->inc = new_unary(N_EXPR, expression());
        expect(")");
        n->then = statement();
        while (local_count > 0 && locals[local_count - 1].depth == depth)
            local_count--;
        depth--;
    } else if (consume("break")) {
        n = new_node(N_BREAK);
        expect(";");
    } else if (consume("continue")) {
        n = new_node(N_CONTINUE);
        expect(";");
    } else if (consume("{")) {
        n = compound_statement();
    } else if (consume(";")) {
        n = new_node(N_BLOCK);
    } else {
        n = new_unary(N_EXPR, expression());
        expect(";");
    }
    return n;
}

/* ============================= Code generation ============================= */

struct loop {
    long breaks[LOOP_JUMPS], continues[LOOP_JUMPS];
    int break_count, continue_count;
};

static struct loop *current_loop;
static long return_jumps[LOOP_JUMPS];
static int return_count;

static void gen(struct node *n);

/* Emits a jump with a 32-bit displacement to fill in later; returns where it is. */
static long jump(const char *opcode, int len)
{
    emit(opcode, len);
    emit32(0);
    return code_len - 4;
}

#define JMP() jump("\xe9", 1)                   /* jmp rel32 */
#define JZ()  jump("\x0f\x84", 2)               /* je  rel32 (after cmp rax, 0) */

/* Makes the jump at "at" land on "target" (displacement is relative to the next instruction). */
static void patch(long at, long target)
{
    long rel = target - (at + 4);
    for (int i = 0; i < 4; i++)
        image[at + i] = (unsigned char)(rel >> (8 * i));
}

static void cmp_zero(void) { EMIT("\x48\x83\xf8\x00"); }   /* cmp rax, 0 */

static void mov_eax(long value)                 /* mov eax, imm32 (also clears the top of rax) */
{
    EMIT("\xb8");
    emit32(value);
}

/* rax = address of a global: mov rax, imm64, with the address patched at link time. */
static void load_global_address(enum section section, long offset)
{
    EMIT("\x48\xb8");                           /* mov rax, imm64 */
    add_fixup(FIX_CODE_ADDR, code_len, section, offset);
    emit64(0);
}

/* rax = address of an lvalue. */
static void gen_addr(struct node *n)
{
    if (n->kind == N_VAR && n->var->local) {
        EMIT("\x48\x8d\x85");                   /* lea rax, [rbp + disp32] */
        emit32(n->var->offset);
    } else if (n->kind == N_VAR) {
        load_global_address(n->var->section, n->var->offset);
    } else if (n->kind == N_DEREF) {
        gen(n->lhs);
    } else {
        error_at(n->line, "not an lvalue (cannot assign or take the address)", NULL);
    }
}

/* rax = value at address rax. An array is not loaded: its value is its address. */
static void load(const struct type *t)
{
    if (t->kind == TY_ARRAY)
        return;
    if (t->kind == TY_CHAR)
        EMIT("\x48\x0f\xbe\x00");               /* movsx rax, byte [rax] */
    else
        EMIT("\x48\x8b\x00");                   /* mov rax, [rax] */
}

/* Stores rax at the address in rdi. */
static void store(const struct type *t)
{
    if (t->kind == TY_ARRAY)
        error("cannot assign to an array");
    if (t->kind == TY_CHAR)
        EMIT("\x88\x07");                       /* mov [rdi], al */
    else
        EMIT("\x48\x89\x07");                   /* mov [rdi], rax */
}

/* rax = rax op rdi */
static void binary_op(enum node_kind op)
{
    switch (op) {
    case N_ADD:    EMIT("\x48\x01\xf8"); break;                     /* add rax, rdi */
    case N_SUB:    EMIT("\x48\x29\xf8"); break;                     /* sub rax, rdi */
    case N_MUL:    EMIT("\x48\x0f\xaf\xc7"); break;                 /* imul rax, rdi */
    case N_DIV:    EMIT("\x48\x99\x48\xf7\xff"); break;             /* cqo; idiv rdi */
    case N_MOD:    EMIT("\x48\x99\x48\xf7\xff\x48\x89\xd0"); break; /* cqo; idiv rdi; mov rax, rdx */
    case N_BITAND: EMIT("\x48\x21\xf8"); break;                     /* and rax, rdi */
    case N_BITOR:  EMIT("\x48\x09\xf8"); break;                     /* or rax, rdi */
    case N_BITXOR: EMIT("\x48\x31\xf8"); break;                     /* xor rax, rdi */
    case N_SHL:    EMIT("\x48\x89\xf9\x48\xd3\xe0"); break;         /* mov rcx, rdi; shl rax, cl */
    case N_SHR:    EMIT("\x48\x89\xf9\x48\xd3\xf8"); break;         /* mov rcx, rdi; sar rax, cl */
    default: {                                  /* Comparisons: cmp rax, rdi; setCC al; movzx */
        static const char setcc[] = { [N_EQ] = '\x94', [N_NE] = '\x95', [N_LT] = '\x9c', [N_LE] = '\x9e' };
        char code[] = { '\x48', '\x39', '\xf8', '\x0f', setcc[op], '\xc0', '\x48', '\x0f', '\xb6', '\xc0' };
        emit(code, sizeof(code));
    }
    }
}

static void gen_call(struct node *n)
{
    struct node *args[ARG_MAX];
    int count = 0;
    for (struct node *a = n->next; a; a = a->next)
        args[count++] = a;
    for (int i = count - 1; i >= 0; i--) {      /* Right to left: argument 0 ends up on top */
        gen(args[i]);
        EMIT("\x50");                           /* push rax */
    }
    if (n->kind == N_SYSCALL) {
        EMIT("\x58\x5f\x5e\x5a\xcd\x80");       /* pop rax, rdi, rsi, rdx; int 0x80 */
        return;
    }
    EMIT("\xe8");                               /* call rel32 */
    add_fixup(FIX_CALL, code_len, SEC_DATA, n->func - funcs);
    emit32(0);
    if (count > 0) {
        EMIT("\x48\x81\xc4");                   /* add rsp, imm32: drop the arguments */
        emit32(count * 8);
    }
}

static void gen_expression(struct node *n)
{
    switch (n->kind) {
    case N_NUM:
        EMIT("\x48\xb8");                       /* mov rax, imm64 */
        emit64(n->value);
        return;
    case N_STR:
        load_global_address(SEC_DATA, n->value);
        return;
    case N_VAR:
        gen_addr(n);
        load(n->type);
        return;
    case N_DEREF:
        gen(n->lhs);
        load(n->type);
        return;
    case N_ADDR:
        gen_addr(n->lhs);
        return;
    case N_CAST:
        gen(n->lhs);
        if (n->type->kind == TY_CHAR)
            EMIT("\x48\x0f\xbe\xc0");           /* movsx rax, al */
        return;
    case N_NEG:
        gen(n->lhs);
        EMIT("\x48\xf7\xd8");                   /* neg rax */
        return;
    case N_BITNOT:
        gen(n->lhs);
        EMIT("\x48\xf7\xd0");                   /* not rax */
        return;
    case N_NOT:
        gen(n->lhs);
        cmp_zero();
        EMIT("\x0f\x94\xc0\x48\x0f\xb6\xc0");   /* sete al; movzx rax, al */
        return;
    case N_ASSIGN:
        gen_addr(n->lhs);
        EMIT("\x50");                           /* push rax (address) */
        gen(n->rhs);
        EMIT("\x5f");                           /* pop rdi */
        store(n->type);
        return;
    case N_OPASSIGN:                            /* [addr] op= value, addr computed once */
        gen_addr(n->lhs);
        EMIT("\x50");                           /* push rax          ; address */
        gen(n->rhs);
        EMIT("\x50");                           /* push rax          ; right operand */
        EMIT("\x48\x8b\x44\x24\x08");           /* mov rax, [rsp+8]  ; address */
        load(n->type);
        EMIT("\x5f");                           /* pop rdi           ; right operand */
        binary_op(n->op);
        EMIT("\x5f");                           /* pop rdi           ; address */
        store(n->type);
        return;
    case N_POSTINC: {                           /* x++: store x+1, the value is the old x */
        long step = n->value * (has_base(n->type) ? n->type->base->size : 1);
        gen_addr(n->lhs);
        EMIT("\x50");                           /* push rax          ; address */
        load(n->type);
        EMIT("\x48\x89\xc1\x48\xbf");           /* mov rcx, rax (old); mov rdi, imm64 */
        emit64(step);
        EMIT("\x48\x01\xf8\x5f");               /* add rax, rdi; pop rdi */
        store(n->type);
        EMIT("\x48\x89\xc8");                   /* mov rax, rcx */
        return;
    }
    case N_LOGAND:
    case N_LOGOR: {                             /* Short circuit: the right side may not run */
        bool is_and = n->kind == N_LOGAND;
        gen(n->lhs);
        cmp_zero();
        long skip1 = jump(is_and ? "\x0f\x84" : "\x0f\x85", 2);    /* je / jne */
        gen(n->rhs);
        cmp_zero();
        long skip2 = jump(is_and ? "\x0f\x84" : "\x0f\x85", 2);
        mov_eax(is_and);                        /* Both sides decided: 1 for &&, 0 for || */
        long end = JMP();
        patch(skip1, code_len);
        patch(skip2, code_len);
        mov_eax(!is_and);
        patch(end, code_len);
        return;
    }
    case N_COND: {
        gen(n->cond);
        cmp_zero();
        long to_else = JZ();
        gen(n->then);
        long to_end = JMP();
        patch(to_else, code_len);
        gen(n->els);
        patch(to_end, code_len);
        return;
    }
    case N_CALL:
    case N_SYSCALL:
        gen_call(n);
        return;
    default:                                    /* Binary operators */
        gen(n->rhs);
        EMIT("\x50");                           /* push rax */
        gen(n->lhs);
        EMIT("\x5f");                           /* pop rdi */
        binary_op(n->kind);
    }
}

static void add_loop_jump(long *list, int *count, long at)
{
    if (*count == LOOP_JUMPS)
        error("too many break/continue/return statements");
    list[(*count)++] = at;
}

static void gen_statement(struct node *n)
{
    switch (n->kind) {
    case N_BLOCK:
        for (struct node *s = n->body; s; s = s->next)
            gen(s);
        return;
    case N_EXPR:
        gen(n->lhs);
        return;
    case N_RETURN:
        if (n->lhs)
            gen(n->lhs);
        add_loop_jump(return_jumps, &return_count, JMP());
        return;
    case N_IF: {
        gen(n->cond);
        cmp_zero();
        long to_else = JZ();
        gen(n->then);
        long to_end = JMP();
        patch(to_else, code_len);
        if (n->els)
            gen(n->els);
        patch(to_end, code_len);
        return;
    }
    case N_FOR: {                               /* init; top: if (!cond) break; body; inc; jmp top */
        struct loop loop = { 0 }, *outer = current_loop;
        current_loop = &loop;
        if (n->init)
            gen(n->init);
        long top = code_len;
        if (n->cond) {
            gen(n->cond);
            cmp_zero();
            add_loop_jump(loop.breaks, &loop.break_count, JZ());
        }
        gen(n->then);
        for (int i = 0; i < loop.continue_count; i++)
            patch(loop.continues[i], code_len);
        if (n->inc)
            gen(n->inc);
        patch(JMP(), top);
        for (int i = 0; i < loop.break_count; i++)
            patch(loop.breaks[i], code_len);
        current_loop = outer;
        return;
    }
    case N_DO: {                                /* top: body; if (cond) jmp top */
        struct loop loop = { 0 }, *outer = current_loop;
        current_loop = &loop;
        long top = code_len;
        gen(n->then);
        for (int i = 0; i < loop.continue_count; i++)
            patch(loop.continues[i], code_len);
        gen(n->cond);
        cmp_zero();
        patch(jump("\x0f\x85", 2), top);         /* jne rel32 */
        for (int i = 0; i < loop.break_count; i++)
            patch(loop.breaks[i], code_len);
        current_loop = outer;
        return;
    }
    case N_BREAK:
    case N_CONTINUE:
        if (!current_loop)
            error_at(n->line, "break/continue outside a loop", NULL);
        if (n->kind == N_BREAK)
            add_loop_jump(current_loop->breaks, &current_loop->break_count, JMP());
        else
            add_loop_jump(current_loop->continues, &current_loop->continue_count, JMP());
        return;
    default:
        gen_expression(n);
    }
}

static void gen(struct node *n) { gen_statement(n); }

static void gen_function(struct func *f, struct node *body)
{
    f->offset = code_len;
    f->defined = true;
    EMIT("\x55\x48\x89\xe5\x48\x81\xec");       /* push rbp; mov rbp, rsp; sub rsp, imm32 */
    emit32((frame_size + 15) & ~15L);
    return_count = 0;
    current_loop = NULL;
    gen(body);
    EMIT("\x31\xc0");                           /* xor eax, eax: falling off the end returns 0 */
    for (int i = 0; i < return_count; i++)
        patch(return_jumps[i], code_len);
    EMIT("\x48\x89\xec\x5d\xc3");               /* mov rsp, rbp; pop rbp; ret */
}

/* ============================= Top level ============================= */

static void function_definition(struct type *ret, const char *name)
{
    struct func *f = find_func(name);
    if (f->defined)
        error("function defined twice");
    f->ret = ret;
    f->variadic = false;
    local_count = 0;
    frame_size = 0;
    node_count = 0;
    depth = 1;
    int params = 0;
    expect("(");
    struct token after = peek();
    if (is("void") && token_is(&after, ")"))   /* f(void): no parameters */
        next();
    while (!consume(")")) {
        if (params > 0)
            expect(",");
        if (consume("...")) {
            f->variadic = true;
            continue;
        }
        char pname[NAME_LEN];
        struct type *t = declarator(type_specifier(), pname);
        if (t->kind == TY_ARRAY)                /* Array parameters are pointers */
            t = pointer_to(t->base);
        if (local_count == LOCAL_MAX)
            error("too many parameters");
        struct var *v = &locals[local_count++];
        memcpy(v->name, pname, strlen(pname) + 1);
        v->type = t;
        v->local = true;
        v->depth = depth;
        v->offset = 16 + 8 * params++;          /* Above the return address and saved rbp */
    }
    if (f->params >= 0 && f->params != params)
        error_at(tok.line, "parameters do not match the declaration of", name);
    f->params = params;
    if (consume(";"))                           /* Only a prototype */
        return;
    expect("{");
    current_func = f;
    struct node *body = compound_statement();
    gen_function(f, body);
}

/* Global variable with an optional constant initializer: a number, or a string for
 * char arrays and char pointers. */
static void global_variable(struct type *t, const char *name)
{
    struct var *v = add_global(name, t);
    if (!consume("=")) {
        if (t->size == 0)
            error("array size missing");
        v->section = SEC_BSS;
        v->offset = reserve_bss(t->size);
        return;
    }
    v->section = SEC_DATA;
    if (tok.kind == TK_STR && t->kind == TY_PTR) {          /* char *s = "..." */
        long length, text = string_literal(&length);
        v->offset = reserve_data(8);
        add_fixup(FIX_DATA_ADDR, v->offset, SEC_DATA, text);
    } else if (tok.kind == TK_STR && t->kind == TY_ARRAY) { /* char s[] = "..." */
        long length, text = string_literal(&length);
        if (t->size == 0)
            v->type = t = array_of(t->base, length);
        if (length > t->size)
            error("string longer than the array");
        v->offset = text;
        reserve_data(t->size - length);                     /* Rest of the array is zero */
    } else {
        bool negative = consume("-");
        if (tok.kind != TK_NUM || !is_integer(t))
            error("global initializer must be a constant");
        long value = negative ? -tok.value : tok.value;
        next();
        v->offset = reserve_data(t->size);
        for (long i = 0; i < t->size; i++)
            data[v->offset + i] = (unsigned char)(value >> (8 * i));
    }
}

static void translation_unit(void)
{
    next();
    while (tok.kind != TK_EOF) {
        struct type *base = type_specifier();
        if (consume(";"))
            continue;
        char name[NAME_LEN];
        struct type *t = declarator(base, name);
        if (!name[0])
            error_at(tok.line, "expected a name", NULL);
        if (is("(")) {
            function_definition(t, name);
            continue;
        }
        for (;;) {
            global_variable(t, name);
            if (!consume(","))
                break;
            t = declarator(base, name);
            if (!name[0])
                error_at(tok.line, "expected a name", NULL);
        }
        expect(";");
    }
}

static void compile_file(const char *name)
{
    long size = file_read(name, source, sizeof(source) - 1);
    if (FAILED(size)) {
        print("cc: cannot read ");
        print(name);
        print("\n");
        exit(1);
    }
    source[size] = '\0';
    file_name = name;
    line = 1;
    cursor = source;
    translation_unit();
}

/* Program entry, at the very start of the code: push the argument, call main, exit. */
static void emit_entry(void)
{
    EMIT("\x57\xe8");                           /* push rdi (argument string); call main */
    add_fixup(FIX_CALL, code_len, SEC_DATA, find_func("main") - funcs);
    emit32(0);
    EMIT("\x48\x89\xc7\x31\xc0\xcd\x80");       /* mov rdi, rax; xor eax, eax (SYS_EXIT); int 0x80 */
}

/* Patches every address now that the sizes of code, data and bss are known. */
static long link(void)
{
    long data_start = (code_len + 15) & ~15L;
    long bss_start = (data_start + data_len + 15) & ~15L;
    if (data_start + data_len > IMAGE_MAX)
        error("program too large");
    for (int i = 0; i < fixup_count; i++) {
        struct fixup *f = &fixups[i];
        if (f->kind == FIX_CALL) {
            struct func *fn = &funcs[f->target];
            if (!fn->defined)
                error_at(fn->line, "undefined function", fn->name);
            patch(f->at, fn->offset);
            continue;
        }
        long address = BASE + (f->section == SEC_DATA ? data_start : bss_start) + f->target;
        unsigned char *where = f->kind == FIX_CODE_ADDR ? image + f->at : data + f->at;
        for (int b = 0; b < 8; b++)
            where[b] = (unsigned char)(address >> (8 * b));
    }
    memcpy(image + data_start, data, (size_t)data_len);
    long header[2] = { EXE_MAGIC, bss_start + bss_len };   /* magic + reserved, memory_size */
    memcpy(image, header, sizeof(header));
    return data_start + data_len;
}

int main(const char *arg)
{
    bool run = arg[0] == '-' && arg[1] == 'r' && arg[2] == ' ';
    const char *input = run ? arg + 3 : arg;
    size_t len = strlen(input);
    if (len < 3 || strcmp(input + len - 2, ".c") != 0 || len - 2 >= NAME_LEN) {
        print("Usage: cc [-r] file.c   (writes the program 'file'; -r also runs it)\n");
        return 1;
    }
    char output[NAME_LEN];
    memcpy(output, input, len - 2);
    output[len - 2] = '\0';

    emit_entry();
    compile_file(LIBC);
    compile_file(input);
    long size = link();
    if (FAILED(file_write(output, image, (size_t)size))) {
        print("cc: cannot write ");
        print(output);
        print("\n");
        return 1;
    }
    if (!run) {
        print("cc: wrote ");
        print(output);
        print(" (");
        print_number(size);
        print(" bytes)\n");
        return 0;
    }
    long id = spawn(output, "");
    return FAILED(id) ? 1 : (int)wait(id);
}
