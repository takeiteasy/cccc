#pragma once

#include "common.h"

// ========== Multi-Register VM Infrastructure ==========
// Register file indices (RISC-V style naming)
// Layout: 32 registers total
//   0     - Zero register (writes discarded)
//   1     - Return address
//   2     - Stack pointer (unused - we have vm->sp)
//   3-4   - Reserved
//   5-9   - Temporaries T0-T4 (caller-saved)
//   10-17 - Arguments/Return A0-A7 (caller-saved)
//   18-25 - Saved S0-S7 (callee-saved, preserved across calls)
//   26-31 - Temporaries T5-T10 (caller-saved)

// Token range for built-in FFI function pointers (goto */call via function
// pointer). Distinct from CCCC_DYN_TOKEN_BASE (-0x4a434300) used for dlopen
// symbols. Token for ffi_table[i] = CCCC_FFI_TOKEN_BASE - i  (all values <=
// CCCC_FFI_TOKEN_BASE).
#define CCCC_FFI_TOKEN_BASE (-0x4a434380LL)

// Widest alignment the VM places an object at: a page, which the data and
// TLS segments (page-aligned) and the frame padding all cover. A larger
// `aligned(N)`/`_Alignas(N)` is placed at this alignment.
#define CCCC_MAX_DATA_ALIGN 4096

// Alignment of the by-value return buffers.
#define CCCC_RETURN_BUFFER_ALIGN 64

// Storage held for a global declared with an incomplete type in an incremental
// unit, so a later unit can size it without moving it.
#define CCCC_UNSIZED_SLOT   (1 << 20)

#define REG_ZERO            0 // Always zero (writes discarded)
#define REG_RA              1 // Return address
#define REG_SP              2 // Stack pointer (unused for now - we have vm->sp)
#define REG_T0              5 // Temporary (caller-saved)
#define REG_T1              6 // Temporary
#define REG_T2              7 // Temporary
#define REG_T3              8 // Temporary
#define REG_T4              9 // Temporary
#define REG_A0              10 // Argument/return value
#define REG_A1              11 // Argument
#define REG_A2              12 // Argument
#define REG_A3              13 // Argument
#define REG_A4              14 // Argument
#define REG_A5              15 // Argument
#define REG_A6              16 // Argument
#define REG_A7              17 // Argument
#define REG_S0              18 // Saved (callee-saved)
#define REG_S1              19 // Saved
#define REG_S2              20 // Saved
#define REG_S3              21 // Saved
#define REG_S4              22 // Saved
#define REG_S5              23 // Saved
#define REG_S6              24 // Saved
#define REG_S7              25 // Saved
#define REG_T5              26 // Temporary (caller-saved)
#define REG_T6              27 // Temporary
#define REG_T7              28 // Temporary
#define REG_T8              29 // Temporary
#define REG_T9              30 // Temporary
#define REG_T10             31 // Temporary
#define NUM_REGS            32

// Floating-point register file indices (for float/double arguments)
// These mirror REG_A* but in the fregs[] array
#define FREG_A0 10 // Float argument/return (maps to fax)
#define FREG_A1 11 // Float argument
#define FREG_A2 12 // Float argument
#define FREG_A3 13 // Float argument
#define FREG_A4 14 // Float argument
#define FREG_A5 15 // Float argument
#define FREG_A6 16 // Float argument
#define FREG_A7 17 // Float argument
#define FREG_S0 18 // Float saved (callee-saved, mirrors REG_S0)
#define FREG_S1 19 // Float saved
#define FREG_S2 20 // Float saved
#define FREG_S3 21 // Float saved

// Instruction encoding macros for new opcodes
// Text segment words are 32-bit. Wide immediates are stored little-endian in
// two consecutive instruction words.
// RRR format: [rd:8|rs1:8|rs2:8|unused:8]
#define ENCODE_RRR(rd, rs1, rs2)                                               \
    ((InstrWord)(rd) | ((InstrWord)(rs1) << 8) | ((InstrWord)(rs2) << 16))
#define ENCODE_RRRS(rd, rs1, rs2, scale)                                       \
    (ENCODE_RRR((rd), (rs1), (rs2)) | ((InstrWord)(scale) << 24))
#define DECODE_RRR(operands, rd, rs1, rs2)                                     \
    do {                                                                       \
        rd  = (operands) & 0xFF;                                               \
        rs1 = ((operands) >> 8) & 0xFF;                                        \
        rs2 = ((operands) >> 16) & 0xFF;                                       \
    } while (0)
#define DECODE_RRRS(operands, rd, rs1, rs2, scale)                             \
    do {                                                                       \
        DECODE_RRR((operands), rd, rs1, rs2);                                  \
        scale = ((operands) >> 24) & 0xFF;                                     \
    } while (0)
#define ENCODE_RRRR(rd, rs1, rs2, rs3)                                         \
    (ENCODE_RRR((rd), (rs1), (rs2)) | ((InstrWord)(rs3) << 24))
#define DECODE_RRRR(operands, rd, rs1, rs2, rs3)                               \
    do {                                                                       \
        DECODE_RRR((operands), rd, rs1, rs2);                                  \
        rs3 = ((operands) >> 24) & 0xFF;                                       \
    } while (0)

// DYNOBJSZ type-word flag: cap at the member, see the opcode's comment.
#define DYNOBJSZ_SUBOBJECT 4

// RR format: [rd:8|rs1:8|unused:16]
#define ENCODE_RR(rd, rs1) ((InstrWord)(rd) | ((InstrWord)(rs1) << 8))
#define DECODE_RR(operands, rd, rs1)                                           \
    do {                                                                       \
        rd  = (operands) & 0xFF;                                               \
        rs1 = ((operands) >> 8) & 0xFF;                                        \
    } while (0)

// Bit-field extract: [OPCODE] [rd:8|rs:8|off:6|w-1:6|unused:4], w in 1..64.
// Bit-field insert: [OPCODE] [rd:8|rs1:8|rs2:8|unused:8]
// [off:6|w-1:6|unused:20]
#define ENCODE_BF(rd, rs, off, w)                                              \
    (ENCODE_RR((rd), (rs)) | ((InstrWord)(off) << 16) |                        \
     ((InstrWord)((w) - 1) << 22))
#define DECODE_BF(operands, rd, rs, off, w)                                    \
    do {                                                                       \
        DECODE_RR((operands), rd, rs);                                         \
        off = ((operands) >> 16) & 0x3F;                                       \
        w   = (((operands) >> 22) & 0x3F) + 1;                                 \
    } while (0)
#define ENCODE_BFW(off, w) ((InstrWord)(off) | ((InstrWord)((w) - 1) << 6))
#define DECODE_BFW(word, off, w)                                               \
    do {                                                                       \
        off = (word) & 0x3F;                                                   \
        w   = (((word) >> 6) & 0x3F) + 1;                                      \
    } while (0)

// A narrow integer return: its size in bytes, plus CC_EXT_UNSIGNED. A host
// callee only defines those bytes of the return register. CALLN carries it
// above rs in its operand word.
#define CC_EXT_UNSIGNED  0x10
#define CALLN_EXT_SHIFT  8

// RI format: [OPCODE] [rd:8|unused:24] [immediate:64 split low, high]
#define ENCODE_R(rd) ((InstrWord)(rd))
#define DECODE_R(operands, rd)                                                 \
    do {                                                                       \
        rd = (operands) & 0xFF;                                                \
    } while (0)

// CHKPA's operand-word bit for the `p - n` form (the RR bytes use 16 bits).
#define CHKPA_SUB ((InstrWord)1 << 16)

// MARKP origin-word bit: another local ends where the object starts, so moving
// back from its address is not checked.
#define MARKP_SHARED_BASE ((InstrWord)1 << 8)

// LEA3 alignment field: log2(A/8) of the alignment the address is
// rounded up to (0 = none, 1..3 = 16/32/64), above the rd byte of LEA3's
// operand word.
#define LEA3_ALIGN_SHIFT 9
#define LEA3_ALIGN_MASK  15

// STKTAG operand-word bit: the range starts at sp and is only marked as in use.
#define STKTAG_AT_SP ((InstrWord)(1 << 8))

// STKTAG operand word: the depth of the block whose epoch tags the address (0 =
// the frame's), above the alignment field.
#define LEA3_SCOPE_SHIFT 13
#define MAX_BLOCK_EPOCH_DEPTH 255

// FRMENT operand: flags in the low byte, the spilled parameter count above.
#define FRMENT_CANARY       ((InstrWord)1)
#define FRMENT_EPOCH        ((InstrWord)2)
#define FRMENT_SPILL_SHIFT  8
// A second word indexes vm->frame_ranges (0 = none).

// FRMEXIT operand bits.
#define FRMEXIT_CANARY 1
#define FRMEXIT_EPOCH  2

static inline long long cc_align_up_ll(long long v, long long a) {
    return (v + a - 1) & ~(a - 1);
}

static inline uint64_t cc_make_u64(InstrWord lo, InstrWord hi) {
    return (uint64_t)lo | ((uint64_t)hi << 32);
}

static inline long long cc_make_i64(InstrWord lo, InstrWord hi) {
    return (long long)cc_make_u64(lo, hi);
}

static inline InstrWord cc_i64_lo(long long val) {
    return (InstrWord)((uint64_t)val & 0xFFFFFFFFu);
}

static inline InstrWord cc_i64_hi(long long val) {
    return (InstrWord)(((uint64_t)val >> 32) & 0xFFFFFFFFu);
}

static inline InstrWord cc_read_word(VirtualMachine *vm) {
    return vm->text_seg[vm->pc++];
}

static inline long long cc_read_i64(VirtualMachine *vm) {
    InstrWord lo = cc_read_word(vm);
    InstrWord hi = cc_read_word(vm);
    return cc_make_i64(lo, hi);
}

static inline void cc_write_i64_at(VirtualMachine *vm, Pc pc, long long val) {
    vm->text_seg[pc]     = cc_i64_lo(val);
    vm->text_seg[pc + 1] = cc_i64_hi(val);
}

static inline long long cc_read_i64_at(VirtualMachine *vm, Pc pc) {
    return cc_make_i64(vm->text_seg[pc], vm->text_seg[pc + 1]);
}

static inline Pc cc_byte_offset_to_pc(long long offset) {
    if (offset < 0 || offset % (long long)sizeof(InstrWord) != 0)
        return CCCC_INVALID_PC;
    uint64_t pc = (uint64_t)offset / sizeof(InstrWord);
    return pc > UINT32_MAX ? CCCC_INVALID_PC : (Pc)pc;
}

static inline long long cc_pc_to_byte_offset(Pc pc) {
    return (long long)pc * (long long)sizeof(InstrWord);
}

/* The register file holds a flat double. A `float` value is stored as its
 * widening, so reads need no precision branch. F32 opcodes round their result
 * through `(float)` before calling cccc_freg_set_f32.
 *
 * A NaN is moved by bits so loads, stores and copies keep a signaling NaN: the
 * hardware conversion would quiet it. The bit tests are integer, so no FP
 * exception is raised. cccc_freg_convert_f32 uses the hardware conversion for
 * a real (float)/(double) cast, which quiets as C requires. */
static inline void cccc_freg_set_f64(VirtualMachine *vm, int reg,
                                     double value) {
    vm->fregs[reg].f64 = value;
}

static inline void cccc_freg_set_f32(VirtualMachine *vm, int reg, float value) {
    union {
        float    f;
        uint32_t u;
    } in = {value};
    if ((in.u & 0x7F800000u) == 0x7F800000u && (in.u & 0x007FFFFFu)) {
        union {
            double   d;
            uint64_t u;
        } out;
        out.u = (uint64_t)(in.u >> 31) << 63 | 0x7FF0000000000000ull |
                (uint64_t)(in.u & 0x007FFFFFu) << 29;
        vm->fregs[reg].f64 = out.d;
        return;
    }
    vm->fregs[reg].f64 = (double)value;
}

static inline double cccc_freg_get_f64(VirtualMachine *vm, int reg) {
    return vm->fregs[reg].f64;
}

static inline float cccc_freg_get_f32(VirtualMachine *vm, int reg) {
    union {
        double   d;
        uint64_t u;
    } in = {vm->fregs[reg].f64};
    uint32_t payload = (uint32_t)((in.u & 0x000FFFFFFFFFFFFFull) >> 29);
    if ((in.u & 0x7FF0000000000000ull) == 0x7FF0000000000000ull && payload) {
        union {
            float    f;
            uint32_t u;
        } out;
        out.u = (uint32_t)(in.u >> 63) << 31 | 0x7F800000u | payload;
        return out.f;
    }
    return (float)in.d;
}

static inline void cccc_freg_convert_f32(VirtualMachine *vm, int rd, int rs) {
    vm->fregs[rd].f64 = (double)(float)vm->fregs[rs].f64;
}

// A NaN's number is what its low bits hold, below the quiet bit. `size` is 4 for
// float and 8 for double, which long double is stored as.
static inline long double fp_quiet_nan(uint64_t number, int size) {
    if (size == 4) {
        uint32_t bits = 0x7FC00000u | (number & 0x3FFFFFu);
        float    f;
        memcpy(&f, &bits, sizeof f);
        return f;
    }
    uint64_t bits = 0x7FF8000000000000u | (number & 0x7FFFFFFFFFFFFu);
    double   d;
    memcpy(&d, &bits, sizeof d);
    return d;
}

static inline uint64_t fp_nan_number(long double nan, int size) {
    float    f = (float)nan;
    double   d = (double)nan;
    uint32_t narrow;
    uint64_t wide;
    memcpy(&narrow, &f, sizeof f);
    memcpy(&wide, &d, sizeof d);
    return size == 4 ? narrow & 0x3FFFFFu : wide & 0x7FFFFFFFFFFFFu;
}

// Stores the signaling NaN with the number of `nan`. It can't be 0, which is
// infinity, so it gets the number gcc and clang use.
static inline void fp_signaling_nan(void *out, long double nan, int size) {
    uint64_t number = fp_nan_number(nan, size);
    uint32_t narrow = 0x7F800000u | (number ? number : 0x200000u);
    uint64_t wide   = 0x7FF0000000000000u | (number ? number : 0x4000000000000u);
    memcpy(out, size == 4 ? (void *)&narrow : (void *)&wide, size);
}

// Defined float->integer conversion for F2I3/F2I3_F32 and the
// matching compile-time constant fold in parse.c's eval2(). A bare
// "(long long)double_value" cast is undefined behavior in the *host* C
// compiler that built cccc whenever the source is NaN, +-infinity, or
// out of range for long long -- the guest would then observe whatever
// the host CPU's convert instruction happens to do (e.g. a saturated
// value on aarch64's FCVTZS, but LLONG_MIN on x86's cvttsd2si on
// overflow), which is neither portable nor IEEE-754/C23-Annex-F
// conformant. Saturating matches what this project's primary
// development platform (aarch64) already does for free, and per C23
// Annex F.4 is a legitimate choice for "invalid" conversions alongside
// raising FE_INVALID:
//   NaN                       -> 0
//   x >= 2^63 (incl. +Inf)    -> LLONG_MAX
//   x <  -2^63 (incl. -Inf)   -> LLONG_MIN
//   otherwise                 -> the plain truncating cast
// The bounds are written as the exact powers of two (both exactly
// representable in a double/float), not as "(double)LLONG_MAX": that
// value rounds *up* to 2^63, so a "x <= (double)LLONG_MAX" guard would
// let x == 2^63 slip through and land back in UB.
static inline long long cccc_f64_to_i64(double x) {
    if (isnan(x)) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    if (x >= 9223372036854775808.0) { // 2^63
        feraiseexcept(FE_INVALID);
        return LLONG_MAX;
    }
    if (x < -9223372036854775808.0) { // -2^63
        feraiseexcept(FE_INVALID);
        return LLONG_MIN;
    }
    return (long long)x;
}

static inline long long cccc_f32_to_i64(float x) {
    if (isnan(x)) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    if (x >= 9223372036854775808.0f) { // 2^63
        feraiseexcept(FE_INVALID);
        return LLONG_MAX;
    }
    if (x < -9223372036854775808.0f) { // -2^63
        feraiseexcept(FE_INVALID);
        return LLONG_MIN;
    }
    return (long long)x;
}

// Defined float->unsigned-integer conversion for F2U3/F2U3_F32
// follow-up to). Same rationale as cccc_f64_to_i64/cccc_f32_to_i64
// above -- a bare "(unsigned long long)double_value" cast is undefined
// behavior in the host compiler for NaN/out-of-range values -- but the
// bounds differ from the signed helpers in two ways worth calling out:
//
//   * The upper guard is 2^64 (18446744073709551616.0, exactly
//     representable in a double/float), not "(double)ULLONG_MAX": that
//     value rounds *up* to exactly 2^64, so a "x > (double)ULLONG_MAX"
//     guard would let x == 2^64 slip through, same trap as the signed
//     LLONG_MAX case documented above.
//   * The lower guard is x <= -1.0, not x < 0. "(unsigned long long)(-0.5)"
//     is well-defined C and must yield 0 with NO FE_INVALID: truncation
//     toward zero happens first, and the truncated value (-0.0) is
//     representable. Only once the truncated magnitude reaches -1 does the
//     conversion become genuinely out of range.
//
//   NaN                       -> 0
//   x >= 2^64 (incl. +Inf)    -> ULLONG_MAX
//   x <= -1.0 (incl. -Inf)    -> 0
//   otherwise                 -> the plain truncating cast
static inline unsigned long long cccc_f64_to_u64(double x) {
    if (isnan(x)) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    if (x >= 18446744073709551616.0) { // 2^64
        feraiseexcept(FE_INVALID);
        return ULLONG_MAX;
    }
    if (x <= -1.0) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    // x is proven finite and in [0, 2^64). x86_64 has no native
    // double->uint64 instruction below AVX-512 (VCVTTSD2USI); typical
    // compiler-generated code for this cast synthesizes it from a signed
    // cvttsd2si on the full magnitude as part of a branchless fixup, which
    // spuriously raises FE_INVALID on real x86 hardware even though the
    // result is exact. aarch64's FCVTZU has no such issue. Since x is
    // already proven in range here, any FE_INVALID raised by the cast
    // itself is spurious -- clear it.
    unsigned long long r = (unsigned long long)x;
    feclearexcept(FE_INVALID);
    return r;
}

static inline unsigned long long cccc_f32_to_u64(float x) {
    if (isnan(x)) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    if (x >= 18446744073709551616.0f) { // 2^64
        feraiseexcept(FE_INVALID);
        return ULLONG_MAX;
    }
    if (x <= -1.0f) {
        feraiseexcept(FE_INVALID);
        return 0;
    }
    // See cccc_f64_to_u64 above: suppress the spurious FE_INVALID that
    // x86_64's software double->uint64 fixup can raise for in-range values.
    unsigned long long r = (unsigned long long)x;
    feclearexcept(FE_INVALID);
    return r;
}

static inline long long cccc_freg_raw_f64(VirtualMachine *vm, int reg) {
    union {
        double    d;
        long long ll;
    } conv;
    conv.d = cccc_freg_get_f64(vm, reg);
    return conv.ll;
}

static inline int cccc_freg_raw_f32(VirtualMachine *vm, int reg) {
    union {
        float f;
        int   i;
    } conv;
    conv.f = cccc_freg_get_f32(vm, reg);
    return conv.i;
}

static inline void cccc_freg_set_raw_f64(VirtualMachine *vm, int reg,
                                         long long bits) {
    union {
        double    d;
        long long ll;
    } conv;
    conv.ll = bits;
    cccc_freg_set_f64(vm, reg, conv.d);
}

static inline void cccc_freg_set_raw_f32(VirtualMachine *vm, int reg,
                                         int bits) {
    union {
        float f;
        int   i;
    } conv;
    conv.i = bits;
    cccc_freg_set_f32(vm, reg, conv.f);
}

static inline int cc_opcode_operand_words(int op) {
    static const int operand_words[] = {
#define X(NAME, OPERANDS)  [NAME] = OPERANDS,
#define XS(NAME, OPERANDS) X(NAME, OPERANDS)
        OPS_X
#undef XS
#undef X
    };
    if (op < 0 || op >= (int)(sizeof(operand_words) / sizeof(operand_words[0])))
        return -1;
    return operand_words[op];
}

static inline int cc_instr_words(int op) {
    int operands = cc_opcode_operand_words(op);
    return operands < 0 ? -1 : operands + 1;
}

static inline const char *cc_opcode_name(int op) {
    static const char *names[] = {
#define X(NAME, OPERANDS)  [NAME] = #NAME,
#define XS(NAME, OPERANDS) X(NAME, OPERANDS)
        OPS_X
#undef XS
#undef X
    };
    if (op < 0 || op >= (int)(sizeof(names) / sizeof(names[0])) || !names[op])
        return NULL;
    return names[op];
}

// true for the `v = alloca(tmp)` assignment declaration (parse.c)
// builds for a VLA local -- new_vla_ptr() (parse.c) has exactly one
// construction site, at that assignment's lhs, so this check is exhaustive.
// Used by serialize_stmt.c to decide whether a block must stay unbraced when
// translated to native C, applied directly to whichever specific ND_BLOCK node
// the caller already has in hand (never recursively hunting through a parent
// for a nested one: declaration()'s per-declarator statements are always
// flat, immediate children of the one ND_BLOCK it builds for that
// declaration, and a genuinely nested user `{ }` scope gets its own
// separate visit from whichever caller is walking the tree, so it never
// needs to be found "through" an enclosing block either).
static inline bool node_is_vla_ptr_assign(Node *n) {
    return n && n->kind == ND_ASSIGN && n->lhs && n->lhs->kind == ND_VLA_PTR;
}

// the initializer of a pointer-to-VLA local (see
// Obj.deferred_vla_ptr_init, ast.h and the matching ND_EXPR_STMT case in
// serialize_stmt()) -- the same "must stay in scope past this block" shape
// as node_is_vla_ptr_assign, just for `int (*p)[n] = &v;` instead of a VLA's
// own `v = alloca(...)`. Returns the assign, NULL when `n` is not the
// recorded initializer.
static inline Node *deferred_vla_ptr_init_of(Node *n) {
    if (n && n->kind == ND_ASSIGN && n->lhs && n->lhs->kind == ND_VAR &&
        obj_size(n->lhs->var)->deferred_vla_ptr_init == n)
        return n;
    return NULL;
}

static inline bool node_is_deferred_vla_ptr_init(Node *n) {
    return deferred_vla_ptr_init_of(n) != NULL;
}

// The variable a statement declares that way, or NULL. A comptime pass may have
// rewritten the initializer in place, so it need not be an assignment any more.
static inline Obj *stmt_deferred_vla_ptr(Node *s) {
    return s && s->kind == ND_EXPR_STMT && s->var &&
                   obj_size(s->var)->deferred_vla_ptr_init == s->lhs
               ? s->var
               : NULL;
}

// true if any of blk's *immediate* statements is a VLA_PTR assignment
// or (follow-up) a deferred pointer-to-VLA initializer. declaration
// bundles a statement's per-declarator initializers into one ND_BLOCK (e.g.
// `int n = 4, v[n];` is a single ND_BLOCK holding both), so a block
// containing such a declarator has to stay unbraced when serialized -- see
// serialize_stmt_list_item() in serialize_stmt.c.
// The no-op statement declaration() leaves where a cleanup var is declared, so
// a native build can declare it there with the host's cleanup attribute.
static inline bool node_is_cleanup_decl(Node *n) {
    return n && n->kind == ND_EXPR_STMT && n->var && obj_attr(n->var)->cleanup_fn &&
           n->lhs && n->lhs->kind == ND_NULL_EXPR;
}

static inline bool fn_has_any_cleanup_vars(Obj *fn) {
    for (Obj *v = obj_fn(fn)->locals; v; v = v->next)
        if (obj_attr(v)->cleanup_fn)
            return true;
    return false;
}

static inline bool block_defines_vla(Node *blk) {
    if (!blk || blk->kind != ND_BLOCK)
        return false;
    for (Node *s = blk->body; s; s = s->next)
        if (s->kind == ND_EXPR_STMT &&
            (node_is_vla_ptr_assign(s->lhs) || stmt_deferred_vla_ptr(s)))
            return true;
    return false;
}

void strarray_push(StringArray *arr, char *s);
void arena_strarray_push(VirtualMachine *vm, StringArray *arr, char *s);
char *format(char *fmt, ...) __attribute__((format(printf, 1, 2)));
char *arena_strdup(VirtualMachine *vm, const char *str);
char *arena_strndup(VirtualMachine *vm, const char *str, int len);
char *arena_format(VirtualMachine *vm, char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
Token *preprocess(VirtualMachine *vm, Token *tok);
