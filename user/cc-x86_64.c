/*
 * cc-x86_64.c — The x86-64 back end of cc: the machine instructions of the stack machine.
 *
 * Included by cc.c (not compiled on its own): it uses cc.c's output buffer. cc.c's code
 * generator describes what to do ("push the value", "jump if zero"); this file says how, in
 * x86-64 machine code bytes (encodings: Intel SDM vol. 2).
 * Registers: the value is in RAX, the second operand in RDI, RCX is a spare, RBP is the frame.
 * Calls: arguments are on the stack, "call" pushes the return address; a function saves RBP,
 * so parameter i is at [rbp + 16 + 8*i].
 */

static void push(void) { EMIT("\x50"); }                    /* push rax */
static void pop_second(void) { EMIT("\x5f"); }              /* pop rdi */

static void load_number(long value)
{
    EMIT("\x48\xb8");                           /* mov rax, imm64 */
    emit64(value);
}

static void load_small(long value)              /* 0 or 1: mov eax, imm32 (clears the top of rax) */
{
    EMIT("\xb8");
    emit32(value);
}

/* rax = an address patched in at link time: mov rax, imm64. Returns where the 8 bytes are. */
static long load_address_slot(void)
{
    EMIT("\x48\xb8");
    emit64(0);
    return code_len - 8;
}

static void load_local_address(long offset)
{
    EMIT("\x48\x8d\x85");                       /* lea rax, [rbp + disp32] */
    emit32(offset);
}

/* rax = value at address rax */
static void load_value(const struct type *t)
{
    if (t->kind == TY_CHAR)
        EMIT("\x48\x0f\xbe\x00");               /* movsx rax, byte [rax] */
    else
        EMIT("\x48\x8b\x00");                   /* mov rax, [rax] */
}

/* Stores rax at the address in rdi. */
static void store_value(const struct type *t)
{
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

/* rax = op rax, for N_NEG, N_BITNOT, N_NOT and a cast to char (N_CAST) */
static void unary_op(enum node_kind op)
{
    switch (op) {
    case N_NEG:    EMIT("\x48\xf7\xd8"); break;                     /* neg rax */
    case N_BITNOT: EMIT("\x48\xf7\xd0"); break;                     /* not rax */
    case N_NOT:    EMIT("\x48\x83\xf8\x00\x0f\x94\xc0\x48\x0f\xb6\xc0"); break;
                                                /* cmp rax, 0; sete al; movzx rax, al */
    default:       EMIT("\x48\x0f\xbe\xc0");                        /* movsx rax, al */
    }
}

static void load_below_top(void)                /* rax = the value pushed before the last one */
{
    EMIT("\x48\x8b\x44\x24\x08");               /* mov rax, [rsp+8] */
}

static void save_spare(void) { EMIT("\x48\x89\xc1"); }      /* mov rcx, rax */
static void restore_spare(void) { EMIT("\x48\x89\xc8"); }   /* mov rax, rcx */

static void load_second_number(long value)
{
    EMIT("\x48\xbf");                           /* mov rdi, imm64 */
    emit64(value);
}

/* Jumps with a 32-bit displacement filled in later by patch(); they return where it is. */
static long jump_with(const char *opcode, int len)
{
    emit(opcode, len);
    emit32(0);
    return code_len - 4;
}

static long jump(void) { return jump_with("\xe9", 1); }                         /* jmp rel32 */
static long jump_if_zero(void) { return jump_with("\x48\x83\xf8\x00\x0f\x84", 6); }    /* cmp rax, 0; je */
static long jump_if_nonzero(void) { return jump_with("\x48\x83\xf8\x00\x0f\x85", 6); } /* cmp rax, 0; jne */

/* Makes the jump or call at "at" land on "target" (relative to the next instruction). */
static void patch(long at, long target)
{
    long rel = target - (at + 4);
    for (int i = 0; i < 4; i++)
        image[at + i] = (unsigned char)(rel >> (8 * i));
}

static long call(void) { return jump_with("\xe8", 1); }                         /* call rel32 */

static void drop_arguments(int count)
{
    EMIT("\x48\x81\xc4");                       /* add rsp, imm32 */
    emit32(count * 8);
}

/* The four values on the stack (number, a, b, c) go to the system call registers. */
static void system_call(void)
{
    EMIT("\x58\x5f\x5e\x5a\xcd\x80");           /* pop rax, rdi, rsi, rdx; int 0x80 */
}

static void prologue(long frame)
{
    EMIT("\x55\x48\x89\xe5\x48\x81\xec");       /* push rbp; mov rbp, rsp; sub rsp, imm32 */
    emit32(frame);
}

static void epilogue(void)
{
    EMIT("\x48\x89\xec\x5d\xc3");               /* mov rsp, rbp; pop rbp; ret */
}

/* Program entry: the kernel passes the argument string in RDI. Push it as main's argument,
 * call main, then exit with its result. Returns where the call's displacement is. */
static long entry_call_main(void)
{
    EMIT("\x57");                               /* push rdi */
    long at = call();
    EMIT("\x48\x89\xc7\x31\xc0\xcd\x80");       /* mov rdi, rax; xor eax, eax (SYS_EXIT); int 0x80 */
    return at;
}
