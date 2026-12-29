// When the peephole pass replaces an instruction by a constant, the VM would
// have computed that constant: for every operation fold_point() knows and
// all register values within the known intervals.
#include "codegen_peep.c"
#include "reference.h"

static long long expected(int op, long long a, long long b, long long c,
                          long long imm) {
    switch (op) {
#define BINARY(name, ref, uns)                                                 \
    case name##3:                                                              \
        return ref_binary(ref, 64, uns, a, b);                                 \
    case name##I3:                                                             \
        return ref_binary(ref, 64, uns, a, imm)
        BINARY(ADD, REF_ADD, false);
        BINARY(AND, REF_AND, false);
        BINARY(OR, REF_OR, false);
        BINARY(XOR, REF_XOR, false);
        BINARY(SHL, REF_SHL, false);
        BINARY(SHR, REF_SHR, false);
        BINARY(USHR, REF_SHR, true);
        BINARY(SEQ, REF_EQ, false);
        BINARY(SNE, REF_NE, false);
        BINARY(SLT, REF_LT, false);
        BINARY(SLE, REF_LE, false);
        BINARY(ULT, REF_LT, true);
        BINARY(ULE, REF_LE, true);
        BINARY(MUL, REF_MUL, false);
#undef BINARY
        case SUB3:
            return ref_binary(REF_SUB, 64, false, a, b);
        case SGT3:
            return ref_binary(REF_LT, 64, false, b, a);
        case SGE3:
            return ref_binary(REF_LE, 64, false, b, a);
        case SGTI3:
            return ref_binary(REF_LT, 64, false, imm, a);
        case SGEI3:
            return ref_binary(REF_LE, 64, false, imm, a);
        case UGTI3:
            return ref_binary(REF_LT, 64, true, imm, a);
        case UGEI3:
            return ref_binary(REF_LE, 64, true, imm, a);
        case NEG3:
            return ref_binary(REF_SUB, 64, false, 0, a);
        case NOT3:
            return a == 0;
        case BNOT3:
            return ref_binary(REF_SUB, 64, false, -1, a);
        case SX1:
            return ref_convert(8, false, a);
        case SX2:
            return ref_convert(16, false, a);
        case SX4:
            return ref_convert(32, false, a);
        case ZX1:
            return ref_convert(8, true, a);
        case ZX2:
            return ref_convert(16, true, a);
        case ZX4:
            return ref_convert(32, true, a);
        case MULADD3:
            return ref_binary(REF_ADD, 64, false, a,
                              ref_binary(REF_MUL, 64, false, b, c));
        case MULADDI3:
            return ref_binary(REF_ADD, 64, false, a,
                              ref_binary(REF_MUL, 64, false, b, imm));
    }
    __CPROVER_assert(false, "fold_point folds only operations listed here");
    return 0;
}

static VirtualMachine vm;
static InstrWord      text[4];
static Peep           peep;
static Facts          facts;
static long long      regs[NUM_REGS];

// Full-width products are out of the solver's reach: with OPERAND_BITS, every
// value has so few bits.
static long long any_value(void) {
#ifdef OPERAND_BITS
    return ref_convert(OPERAND_BITS, false, nondet_ll());
#else
    return nondet_ll();
#endif
}

static void any_register(int r) {
    facts.lo[r] = any_value();
    facts.hi[r] = any_value();
    regs[r]     = any_value();
    __CPROVER_assume(facts.lo[r] <= regs[r] && regs[r] <= facts.hi[r]);
}

static void check(int op, int r1, int r2, int r3) {
    Insn in = {.op = op};
    in.known = op_spec(op, &in.spec);
    if (!in.known || !(in.spec.flags & SP_PURE))
        return;
    text[1] = (InstrWord)(4 | r1 << 8 | r2 << 16 | r3 << 24);
    long long imm = any_value();
    text[2] = (InstrWord)imm;
    text[3] = (InstrWord)(imm >> 32);
    any_register(1);
    any_register(2);
    any_register(3);
#define REG(i, r) (in.spec.role[i] == R_IU ? regs[r] : 0)
    long long out;
    if (fold_point(&peep, &in, op, &facts, &out))
        __CPROVER_assert(out == expected(op, REG(1, r1), REG(2, r2), REG(3, r3),
                                         cc_read_i64_at(&vm, 2)),
                         "the folded value is the computed one");
#undef REG
}

static bool multiplies(int op) {
    return op == MUL3 || op == MULI3 || op == MULADD3 || op == MULADDI3;
}

// The multiplications are a proof of their own (-DMULTIPLY): they need
// narrow operands.
int main(void) {
#ifdef MULTIPLY
    bool multiply = true;
#else
    bool multiply = false;
#endif
    vm.text_seg = text;
    peep.vm     = &vm;
    for (int op = 0; op < OP_COUNT; op++) {
        if (multiplies(op) != multiply || op % SHARDS != SHARD)
            continue;
        check(op, 1, 2, 3);
        check(op, 1, 1, 1);
    }
}
