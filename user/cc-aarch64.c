/*
 * cc-aarch64.c — The AArch64 back end of cc: the machine instructions of the stack machine.
 *
 * Included by cc.c (not compiled on its own), like cc-x86_64.c, with the same functions.
 * Every A64 instruction is 4 bytes; each one is built here as a 32-bit number and stored
 * little-endian (encodings: ARM ARM C6, checked against "aarch64-linux-gnu-as").
 * Registers: the value is in x0, the second operand in x1, x2 is a spare, x29 is the frame
 * pointer, x8 the system call number. A stack slot is 8 bytes, as on x86: the kernel leaves
 * the stack alignment check for programs off (SCTLR_EL1.SA0), so sp need not stay 16-aligned.
 * Calls: "bl" puts the return address in x30; the prologue saves x29 and x30 together, so
 * parameter i is at [x29 + 16 + 8*i], the same layout as on x86.
 * A64 instructions hold only small constants, so a 64-bit number is a "literal": stored in
 * the code right after an "ldr" that reads it, with a branch over it.
 * Differences from x86: dividing by zero gives 0 (sdiv does not trap).
 */

#define A64_LDR_LITERAL  0x58000040u    /* ldr xT, [pc + 8]    (T in bits 0-4) */
#define A64_B_OVER_8     0x14000003u    /* b pc + 12: over an 8-byte literal */
#define A64_MOVZ         0xD2800000u    /* mov xT, #imm16      (imm16 in bits 5-20) */
#define A64_B            0x14000000u    /* b label             (imm26: offset / 4) */
#define A64_BL           0x94000000u    /* bl label */
#define A64_CBZ          0xB4000000u    /* cbz x0, label       (imm19 in bits 5-23) */
#define A64_CBNZ         0xB5000000u
#define A64_OPCODE_MASK  0xFC000000u    /* Bits 26-31 tell b/bl (imm26) from cbz/cbnz (imm19) */
#define A64_IMM26_MASK   0x03FFFFFFu
#define A64_IMM19_MASK   0x7FFFFu
#define A64_ADD_SP_IMM   0x910003FFu    /* add sp, sp, #imm12  (imm12 in bits 10-21) */
#define X0 0
#define X1 1

static void emit_a64(unsigned long instruction) { emit32((long)instruction); }

static void push(void) { emit_a64(0xF81F8FE0); }            /* str x0, [sp, #-8]! */
static void pop_second(void) { emit_a64(0xF84087E1); }      /* ldr x1, [sp], #8 */

/* reg = a 64-bit constant (ldr literal; b over it; the 8 bytes). Returns where they are. */
static long load_literal(int reg, long value)
{
    emit_a64(A64_LDR_LITERAL | (unsigned)reg);
    emit_a64(A64_B_OVER_8);
    emit64(value);
    return code_len - 8;
}

static void load_number(long value) { load_literal(X0, value); }
static void load_second_number(long value) { load_literal(X1, value); }
static long load_address_slot(void) { return load_literal(X0, 0); }

static void load_small(long value)              /* 0 or 1 */
{
    emit_a64(A64_MOVZ | (unsigned long)value << 5);
}

static void load_local_address(long offset)
{
    load_literal(X0, offset);
    emit_a64(0x8B0003A0);                       /* add x0, x29, x0 */
}

/* x0 = value at address x0 */
static void load_value(const struct type *t)
{
    if (t->kind == TY_CHAR)
        emit_a64(0x39800000);                   /* ldrsb x0, [x0] */
    else
        emit_a64(0xF9400000);                   /* ldr x0, [x0] */
}

/* Stores x0 at the address in x1. */
static void store_value(const struct type *t)
{
    if (t->kind == TY_CHAR)
        emit_a64(0x39000020);                   /* strb w0, [x1] */
    else
        emit_a64(0xF9000020);                   /* str x0, [x1] */
}

/* x0 = x0 op x1 */
static void binary_op(enum node_kind op)
{
    switch (op) {
    case N_ADD:    emit_a64(0x8B010000); break;                     /* add x0, x0, x1 */
    case N_SUB:    emit_a64(0xCB010000); break;                     /* sub x0, x0, x1 */
    case N_MUL:    emit_a64(0x9B017C00); break;                     /* mul x0, x0, x1 */
    case N_DIV:    emit_a64(0x9AC10C00); break;                     /* sdiv x0, x0, x1 */
    case N_MOD:    emit_a64(0x9AC10C02);                            /* sdiv x2, x0, x1 */
                   emit_a64(0x9B018040); break;                     /* msub x0, x2, x1, x0: x0 - x2*x1 */
    case N_BITAND: emit_a64(0x8A010000); break;                     /* and x0, x0, x1 */
    case N_BITOR:  emit_a64(0xAA010000); break;                     /* orr x0, x0, x1 */
    case N_BITXOR: emit_a64(0xCA010000); break;                     /* eor x0, x0, x1 */
    case N_SHL:    emit_a64(0x9AC12000); break;                     /* lsl x0, x0, x1 */
    case N_SHR:    emit_a64(0x9AC12800); break;                     /* asr x0, x0, x1 */
    default: {                                  /* Comparisons: cmp x0, x1; cset x0, CC */
        static const unsigned long cset[] = { [N_EQ] = 0x9A9F17E0, [N_NE] = 0x9A9F07E0,
                                              [N_LT] = 0x9A9FA7E0, [N_LE] = 0x9A9FC7E0 };
        emit_a64(0xEB01001F);
        emit_a64(cset[op]);
    }
    }
}

/* x0 = op x0, for N_NEG, N_BITNOT, N_NOT and a cast to char (N_CAST) */
static void unary_op(enum node_kind op)
{
    switch (op) {
    case N_NEG:    emit_a64(0xCB0003E0); break;                     /* neg x0, x0 */
    case N_BITNOT: emit_a64(0xAA2003E0); break;                     /* mvn x0, x0 */
    case N_NOT:    emit_a64(0xF100001F);                            /* cmp x0, #0 */
                   emit_a64(0x9A9F17E0); break;                     /* cset x0, eq */
    default:       emit_a64(0x93401C00);                            /* sxtb x0, w0 */
    }
}

static void load_below_top(void) { emit_a64(0xF94007E0); }  /* ldr x0, [sp, #8] */
static void save_spare(void) { emit_a64(0xAA0003E2); }      /* mov x2, x0 */
static void restore_spare(void) { emit_a64(0xAA0203E0); }   /* mov x0, x2 */

/* Branches whose offset patch() fills in later; they return where the instruction is. */
static long branch(unsigned long instruction)
{
    emit_a64(instruction);
    return code_len - 4;
}

static long jump(void) { return branch(A64_B); }
static long jump_if_zero(void) { return branch(A64_CBZ); }
static long jump_if_nonzero(void) { return branch(A64_CBNZ); }
static long call(void) { return branch(A64_BL); }

/* Makes the branch at "at" land on "target". The offset counts instructions (4 bytes) from
 * the branch itself: 26 bits for b/bl, 19 bits (bits 5-23) for cbz/cbnz. */
static void patch(long at, long target)
{
    unsigned long insn = (unsigned long)image[at] | (unsigned long)image[at + 1] << 8 |
                         (unsigned long)image[at + 2] << 16 | (unsigned long)image[at + 3] << 24;
    unsigned long words = (unsigned long)((target - at) / 4);
    if ((insn & A64_OPCODE_MASK) == A64_B || (insn & A64_OPCODE_MASK) == A64_BL)
        insn = (insn & ~A64_IMM26_MASK) | (words & A64_IMM26_MASK);
    else
        insn = (insn & ~(A64_IMM19_MASK << 5)) | (words & A64_IMM19_MASK) << 5;
    for (int i = 0; i < 4; i++)
        image[at + i] = (unsigned char)(insn >> (8 * i));
}

static void drop_arguments(int count)           /* ARG_MAX * 8 fits in the 12-bit constant */
{
    emit_a64(A64_ADD_SP_IMM | (unsigned long)(count * 8) << 10);
}

/* The four values on the stack (number, a, b, c) go to the system call registers. */
static void system_call(void)
{
    emit_a64(0xF84087E8);                       /* ldr x8, [sp], #8 */
    emit_a64(0xF84087E0);                       /* ldr x0, [sp], #8 */
    emit_a64(0xF84087E1);                       /* ldr x1, [sp], #8 */
    emit_a64(0xF84087E2);                       /* ldr x2, [sp], #8 */
    emit_a64(0xD4000001);                       /* svc #0 */
}

static void prologue(long frame)
{
    emit_a64(0xA9BF7BFD);                       /* stp x29, x30, [sp, #-16]! */
    emit_a64(0x910003FD);                       /* mov x29, sp */
    load_literal(X1, frame);
    emit_a64(0xCB2163FF);                       /* sub sp, sp, x1 */
}

static void epilogue(void)
{
    emit_a64(0x910003BF);                       /* mov sp, x29 */
    emit_a64(0xA8C17BFD);                       /* ldp x29, x30, [sp], #16 */
    emit_a64(0xD65F03C0);                       /* ret */
}

/* Program entry: the kernel passes the argument string in x0. Push it as main's argument,
 * call main, then exit with its result (already in x0). Returns where the call is. */
static long entry_call_main(void)
{
    push();
    long at = call();
    emit_a64(A64_MOVZ | 8);                     /* mov x8, #0 (SYS_EXIT) */
    emit_a64(0xD4000001);                       /* svc #0 */
    return at;
}
