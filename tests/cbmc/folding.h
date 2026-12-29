// Applies an operator to constants of every pair of integer types; the values
// are arbitrary, so each check covers all of them.
#pragma once
#include "reference.h"

typedef struct {
    Node      node, a, b;
    Type      result, left, right;
    long long expected;
    bool      may_refuse; // left to run instead of folded
} Case;

#define PLAIN(k, size_, uns)                                                   \
    {.kind = k, .size = size_, .align = size_, .is_unsigned = uns}
#define BITINT(bits, size_, uns)                                               \
    {.kind = TY_BITINT, .size = size_, .align = size_, .is_unsigned = uns,     \
     .bit_width = bits}

// The types an operator works in come first.
static const Type TYPES[] = {
    PLAIN(TY_INT, 4, false),  PLAIN(TY_INT, 4, true),
    PLAIN(TY_LONG, 8, false), PLAIN(TY_LONG, 8, true),
    BITINT(7, 1, false),      BITINT(7, 1, true),
    BITINT(33, 8, false),     BITINT(33, 8, true),
    BITINT(63, 8, false),     BITINT(63, 8, true),
    PLAIN(TY_CHAR, 1, false), PLAIN(TY_CHAR, 1, true),
    PLAIN(TY_SHORT, 2, false), PLAIN(TY_SHORT, 2, true),
    PLAIN(TY_BOOL, 1, true),
};
enum { N_OPERAND_TYPES = 10, N_TYPES = sizeof TYPES / sizeof TYPES[0] };

static int bits_of(const Type *ty) {
    return ty->kind == TY_BITINT ? ty->bit_width : ty->size * 8;
}

static long long convert(const Type *ty, long long v) {
    return ty->kind == TY_BOOL ? v != 0
                               : ref_convert(bits_of(ty), ty->is_unsigned, v);
}

static void set_up(Case *c, NodeKind kind, const Type *result, const Type *left) {
    c->result     = *result;
    c->left       = *left;
    c->a          = (Node){.kind = ND_NUM, .ty = &c->left};
    c->a.val      = convert(left, nondet_ll());
    c->node       = (Node){.kind = kind, .ty = &c->result, .lhs = &c->a};
    c->may_refuse = left->kind == TY_BITINT || result->kind == TY_BITINT;
}

static void check(Case *c); // folds c->node and compares with c->expected

static void check_casts(void) {
    for (int from = 0; from < N_TYPES; from++)
        for (int to = 0; to < N_TYPES; to++) {
            if (to % SHARDS != SHARD)
                continue;
#ifdef NO_CASTS_TO_BOOL
            if (TYPES[to].kind == TY_BOOL)
                continue;
#endif
            Case c;
            set_up(&c, ND_CAST, &TYPES[to], &TYPES[from]);
            c.expected = convert(&TYPES[to], c.a.val);
            check(&c);
        }
}

static void check_unary(void) {
    for (int i = 0; i < N_OPERAND_TYPES; i++) {
        const Type *ty = &TYPES[i];
        Case        c;
        set_up(&c, ND_NEG, ty, ty);
        c.expected = convert(ty, (long long)(0 - (uint64_t)c.a.val));
        check(&c);
        set_up(&c, ND_BITNOT, ty, ty);
        c.expected = convert(ty, -1 - c.a.val);
        check(&c);
        set_up(&c, ND_NOT, &TYPES[0], ty);
        c.expected = c.a.val == 0;
        check(&c);
    }
}

// The operands have the common type, as add_type() leaves them; only a shift
// count has its own.
static void check_binary(RefOp first, RefOp last) {
    static const NodeKind KINDS[] = {
        [REF_ADD] = ND_ADD,  [REF_SUB] = ND_SUB,    [REF_AND] = ND_BITAND,
        [REF_OR] = ND_BITOR, [REF_XOR] = ND_BITXOR, [REF_SHL] = ND_SHL,
        [REF_SHR] = ND_SHR,  [REF_EQ] = ND_EQ,      [REF_NE] = ND_NE,
        [REF_LT] = ND_LT,    [REF_LE] = ND_LE,      [REF_MUL] = ND_MUL,
        [REF_DIV] = ND_DIV,  [REF_MOD] = ND_MOD};
    for (int i = 0; i < N_OPERAND_TYPES; i++)
        for (int op = first; op <= last; op++) {
            if ((i + op) % SHARDS != SHARD)
                continue;
            const Type *ty      = &TYPES[i];
            bool        shift   = op == REF_SHL || op == REF_SHR;
            bool        compare = op >= REF_EQ && op <= REF_LE;
            Case        c;
            set_up(&c, KINDS[op], compare ? &TYPES[0] : ty, ty);
            c.right    = shift ? TYPES[2] : *ty;
            c.b        = (Node){.kind = ND_NUM, .ty = &c.right};
            c.b.val    = convert(&c.right, nondet_ll());
            c.node.rhs = &c.b;
            if (shift && (c.b.val < 0 || c.b.val >= bits_of(ty)))
                continue;
#ifdef OPERAND_BITS
            // Full-width products and quotients are out of the solver's reach.
            if (c.a.val != ref_convert(OPERAND_BITS, false, c.a.val) ||
                c.b.val != ref_convert(OPERAND_BITS, false, c.b.val))
                continue;
#endif
            if (op == REF_DIV || op == REF_MOD) {
                if (c.b.val == 0)
                    continue;
                if (c.b.val == -1)
                    c.may_refuse = true;
            }
            c.expected = ref_binary(op, bits_of(ty), ty->is_unsigned, c.a.val,
                                    c.b.val);
            check(&c);
        }
}

static void check_simple(void) {
    check_binary(REF_ADD, REF_LE);
}

static void check_multiply(void) {
    check_binary(REF_MUL, REF_MUL);
}

static void check_divide(void) {
    check_binary(REF_DIV, REF_MOD);
}

// CHECK is one of check_casts, check_unary, check_simple, check_multiply and
// check_divide: together they are too much for one run.
int main(void) {
    CHECK();
}
