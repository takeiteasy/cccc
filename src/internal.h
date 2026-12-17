/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.

 This file was original part of chibicc by Rui Ueyama (MIT)
 https://github.com/rui314/chibicc
*/

#pragma once

#include "cccc.h"
#include "comptime_policy.h"
#include "float16.h"

#include <fenv.h> // for feraiseexcept(FE_INVALID) in cccc_f64_to_i64/cccc_f32_to_i64 (#775)

#ifndef __has_include
#define __has_include(x) 0
#endif

#if __has_include(<stdnoreturn.h>)
#include <stdnoreturn.h>
#else
#define noreturn
#endif

// __attribute__ is a keyword under the GNU family (gcc/clang), never a
// predefined macro, so the old `#ifndef __attribute__` guard here never
// fired -- the strip below was unconditional. Under a *real* gcc that
// mattered: it deleted the __gnu_inline__ out of Darwin's __header_inline /
// glibc's __extern_inline (`extern __inline __attribute__((__gnu_inline__))`),
// leaving a bare `extern __inline` -- a C99 external definition under
// -std=c23 -- so every TU reaching <ctype.h> emitted all 53 ctype/wctype
// helpers and cccc build's own link died on duplicate symbols (#1199). Clang
// was never affected: its __header_inline resolves to plain `inline`, so
// there was nothing for the strip to break. The strip only exists for
// compilers with no __attribute__ support at all; keep it for those alone.
#if !defined(__GNUC__) && !defined(__clang__)
#define __attribute__(x)
#endif

// Product release version (#883). Stamped by tools/release.sh into an
// annotated git tag; it is not otherwise derived from git automatically.
#ifndef CCCC_RELEASE_VERSION
#define CCCC_RELEASE_VERSION "0.37.1"
#endif

// Git describe string, passed by build.c/Makefile via -DCCCC_GIT_DESC=...
// when building inside a git checkout. Absent from release tarballs (no
// .git), so --version falls back to CCCC_RELEASE_VERSION alone.
#ifndef CCCC_GIT_DESC
#define CCCC_GIT_DESC ""
#endif

// Value of the stack and heap canaries (--safety=stack-canaries,heap-canaries).
#define STACK_CANARY 0xDEADBEEFCAFEBABELL

// A function whose body is emitted only when something calls it: `static
// inline`, or a GNU `extern inline` definition (see Obj.is_gnu_inline).
static inline bool obj_is_inline_only(const Obj *fn) {
    return (fn->is_static && fn->is_inline) || fn->is_gnu_inline;
}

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

// LEA3 alignment field (#1137): log2(A/8) of the alignment the address is
// rounded up to (0 = none, 1..3 = 16/32/64), above the rd byte of LEA3's
// operand word.
#define LEA3_ALIGN_SHIFT 9
#define LEA3_ALIGN_MASK  15

// LEA3R operand-word bit: the address stays unrecorded, and any stale tag a
// dead frame left there is dropped.
#define LEA3_NO_RECORD ((InstrWord)(1 << 8))

// LEA3R and STKTAG operand words: the depth of the block whose epoch tags the
// address (0 = the frame's), above the alignment field.
#define LEA3_SCOPE_SHIFT 13
#define MAX_BLOCK_EPOCH_DEPTH 255

// FRMENT operand: flags in the low byte, the spilled parameter count above.
#define FRMENT_CANARY       ((InstrWord)1)
#define FRMENT_EPOCH_AGG    ((InstrWord)2)
#define FRMENT_EPOCH_SCALAR ((InstrWord)4)
#define FRMENT_CFI          ((InstrWord)8)
#define FRMENT_SPILL_SHIFT  8

// FRMEXIT operand bits.
#define FRMEXIT_CANARY 1
#define FRMEXIT_EPOCH  2
#define FRMEXIT_CFI    4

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

// Defined float->integer conversion for F2I3/F2I3_F32 (#775) and the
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

// Defined float->unsigned-integer conversion for F2U3/F2U3_F32 (#780,
// follow-up to #775). Same rationale as cccc_f64_to_i64/cccc_f32_to_i64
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

// #964: true for the `v = alloca(tmp)` assignment declaration() (parse.c)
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

// #973 follow-up: the initializer of a pointer-to-VLA local (see
// Obj.deferred_vla_ptr_init, cccc.h and the matching ND_EXPR_STMT case in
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

// #964: true if any of blk's *immediate* statements is a VLA_PTR assignment
// or (#973 follow-up) a deferred pointer-to-VLA initializer. declaration()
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

static inline bool block_defines_vla(Node *blk) {
    if (!blk || blk->kind != ND_BLOCK)
        return false;
    for (Node *s = blk->body; s; s = s->next)
        if (s->kind == ND_EXPR_STMT && (node_is_vla_ptr_assign(s->lhs) ||
                                        node_is_deferred_vla_ptr_init(s->lhs)))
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

//
// tokenize.c
//

noreturn void error(char *fmt, ...) __attribute__((cold, format(printf, 1, 2)));
uint64_t cccc_warning_mask_for_name(const char *name);
bool cccc_warning_is_group_name(const char *name);
noreturn void error_at(VirtualMachine *vm, char *loc, char *fmt, ...)
    __attribute__((cold, format(printf, 3, 4)));
noreturn void error_tok(VirtualMachine *vm, Token *tok, char *fmt, ...)
    __attribute__((cold, format(printf, 3, 4)));
noreturn void error_vm(VirtualMachine *vm, char *fmt, ...)
    __attribute__((cold, format(printf, 2, 3)));
bool error_tok_recover(VirtualMachine *vm, Token *tok, char *fmt, ...)
    __attribute__((cold, format(printf, 3, 4)));
void warn_at(VirtualMachine *vm, char *loc, CCCCWarning category, char *fmt,
             ...) __attribute__((cold, format(printf, 4, 5)));
void warn_tok(VirtualMachine *vm, Token *tok, CCCCWarning category, char *fmt,
              ...) __attribute__((cold, format(printf, 4, 5)));
const char *cccc_warning_name(CCCCWarning warning);
bool node_is_stmt_kind(Node *n);
// Comptime list builtins: claims each node of a chain a macro result or splice
// is about to link; errors on one another list already holds.
void cc_claim_spliced_chain(VirtualMachine *vm, Node *head);
bool equal(Token *tok, const char *op);
bool cc_tokens_same(const Token *a, const Token *b);
Token *skip(VirtualMachine *vm, Token *tok, char *op);
bool consume(VirtualMachine *vm, Token **rest, Token *tok, char *str);
void convert_pp_tokens(VirtualMachine *vm, Token *tok);
// Diagnostics the tokenizer only marks, so that skipped text raises none.
void cc_report_deferred(VirtualMachine *vm, Token *tok);
// Warns once for each file's first pre-C99 `//` comment outside skipped text.
void cc_warn_line_comments(VirtualMachine *vm);
// Forgets the comments of `file` between `from` and `to`.
void cc_skip_line_comments(File *file, char *from, char *to);
// A TK_STRAY that opens an unmatched quote.
bool cc_is_stray_quote(const Token *tok);
// For a plain literal that joins a u8 one.
void cc_require_utf8(VirtualMachine *vm, Token *tok);
// A header cccc ships, from disk, the embedded table or an injected copy.
bool cc_file_is_own_header(VirtualMachine *vm, const char *filename);
// The passes the parser's token stream gets after macro expansion.
void cc_finish_pp_tokens(VirtualMachine *vm, Token *tok);
// Whether a number token is an integer constant, converted or not.
bool cc_pp_number_is_int(VirtualMachine *vm, Token *tok);
File *new_file(VirtualMachine *vm, const char *name, int file_no, char *contents);
Token *tokenize_string_literal(VirtualMachine *vm, Token *tok, Type *basety);
Token *tokenize(VirtualMachine *vm, File *file);
// The call `#pragma cccc reader NAME "path"` stands for.
Token *cc_reader_file_token(VirtualMachine *vm, Token *name, Token *path,
                            char *resolved);
Token *tokenize_file(VirtualMachine *vm, char *filename, bool allow_shebang);
Token *cc_token_alloc(VirtualMachine *vm);
void cc_token_release(VirtualMachine *vm, Token *first, Token *last);
Token *tokenize_string(VirtualMachine *vm, const char *name, const char *contents);
// The file name of a line typed at a REPL prompt.
#define CCCC_REPL_UNIT "<repl>"
// The file name of the forced_includes lines.
#define CCCC_PRELUDE_FILE "<prelude>"
unsigned char *read_binary_file(VirtualMachine *vm, char *path,
                                size_t *out_size);

#undef unreachable
#define unreachable() error("internal error at %s:%d", __FILE__, __LINE__)

//
// preprocess.c
//

char *cccc_path_find_executable(const char *name);
char *cccc_find_native_cc(void);
char *cccc_find_build_cc(
    void); // #1198: cccc build's own compiler, separate from a native build's
void define_std_macros(VirtualMachine *vm);
const char *get_std_header(const char *filename);
const char *get_stdlib_reg_fn_name(const char *header);
const char *get_std_header_name(int i);
char *search_include_paths(VirtualMachine *vm, char *filename, int filename_len,
                           bool is_system);
Token *tokenize_private_header(VirtualMachine *vm, char *name, char *tag);
void cc_scan_source_for_mode_attrs(const char *path, bool *wants_test,
                                   bool *wants_build); // #1272
void init_macros(VirtualMachine *vm);
void define_macro(VirtualMachine *vm, char *name, char *buf);
void undef_macro(VirtualMachine *vm, char *name);
// Replacement text of the defined object-like macro `name`, or NULL.
char *cc_object_macro_text(VirtualMachine *vm, const char *name);
// Names of the system-header macros that expand to a member path ending in
// their own name, sorted, NULL-terminated (arena-allocated).
char **cc_member_alias_macro_names(VirtualMachine *vm);
Token *preprocess(VirtualMachine *vm, Token *tok);
bool is_compiler_owned_header(const char *name);
void drop_system_function_macros(VirtualMachine *vm);
bool try_extract_attr_macro(VirtualMachine *vm, Token **tok_ptr,
                            bool emit_scan);
// The user [[cccc::comptime(attribute(...))]] handler for [[ns::name]], or NULL.
MacroFn *find_attribute_macro(VirtualMachine *vm, Token *ns, Token *name);
// The attribute registry (src/core/attr_registry.c).
typedef enum { ATTR_CCCC, ATTR_STD, ATTR_GNU } AttrCategory;
enum {
    ATTR_OUT_GNU = 1, // a cccc attribute GCC shares: preprocessed output prints
                      // it as GNU
    ATTR_KEYWORD_ALIAS = 4, // also spelled `__name` / `__name__` outside [[ ]]
    ATTR_OUT_NO_GNU = 8, // a standard attribute with no GNU form: dropped from
                         // GNU-spelled output
    ATTR_OUT_KEEP       = 32, // a cccc attribute preprocessed output keeps
    ATTR_OUT_GNU_VENDOR = 16, // the `gnu::`/`clang::`/`__attribute__`
                              // spellings print as GNU; the cccc ones stay
                              // cccc
};
// The `[[ns::name]]` namespaces a row accepts; `__attribute__` needs none.
enum {
    ATTR_NS_NONE  = 1, // unscoped `[[name]]`
    ATTR_NS_GNU   = 2, // `gnu::` / `__gnu__::`
    ATTR_NS_CLANG = 4, // `clang::` / `__clang__::`
    ATTR_NS_CCCC  = 8, // `cccc::`
};
// A name the preprocessor consumes structurally instead of the parser.
typedef enum {
    ATTR_MARK_NONE,
    ATTR_MARK_COMPTIME,
    ATTR_MARK_TEST,
    ATTR_MARK_TEST_SETUP,
    ATTR_MARK_TEST_TEARDOWN,
    ATTR_MARK_BUILD,
} AttrMarker;
typedef struct VarAttr VarAttr;
struct AttrDef;
// Where an attribute was written.
typedef struct {
    const struct AttrDef *def; // the registry row being applied
    Token *attr_tok;           // first token: the namespace when there is one
    Token *name_tok;           // the attribute name
    Token *ns;                 // the `[[ns::name]]` namespace, or NULL
    Token *shown_tok;      // where an unknown-attribute warning's name starts
    bool   c23;            // `[[ ]]` form, whose namespace must match the row
    bool   quiet_if_known; // a name __has_attribute reports is not warned about
    bool   allow_ty_align; // packed/aligned may change `ty`; see
                           // c23_attribute_list_ex()
} AttrSite;
// Applies one attribute to `ty` and/or `attr`. `tok` is the token after the
// name; the token after the attribute is returned.
typedef Token *AttrApplyFn(VirtualMachine *vm, Token *tok, const AttrSite *site,
                           Type *ty, VarAttr *attr);
typedef struct AttrDef {
    const char  *name;
    AttrCategory cat;
    bool         has_attr;
    long         date; // __has_c_attribute value
    unsigned     ns;   // ATTR_NS_* accepted
    const char  *out_ns; // "gnu::" or "clang::": the `[[ ]]` spelling suggested
    unsigned     flags;
    AttrApplyFn *apply; // NULL: not applied by the parser
    AttrMarker   marker;
    const char  *gnu_name; // a standard attribute's GNU name, when it differs
} AttrDef;
// The preprocessor leaves `<marker>(spec) name;` where a
// [[cccc::comptime(operator(...))]] function was; its `loc` is this array, which
// no source text can be.
extern const char cc_operator_bind_text[];
bool              cc_is_operator_bind(Token *tok);

// The token after the attribute group or asm label at `tok`, or `tok` when none
// starts there.
Token *cc_skip_declarator_suffix(Token *tok);

// The list `a` followed by what `b` adds to it; neither is modified.
OpaqueAttr *cc_opaque_merge(VirtualMachine *vm, OpaqueAttr *a,
                            const OpaqueAttr *b);
// The tokens from `start` up to `end`, as source.
void cc_print_token_run(FILE *f, Token *start, Token *end);
// True for a weak symbol nothing defines, whose address is null.
bool cc_is_weak_undefined(VirtualMachine *vm, Obj *obj);
// Points every use of an alias at its target and drops the alias from `prog`.
Obj *cc_resolve_aliases(VirtualMachine *vm, Obj *prog);
// The parse-time handlers the registry rows name (src/core/parse_types.c).
AttrApplyFn attr_optimize, attr_cleanup, attr_packed, attr_aligned,
    attr_nonnull, attr_returns_nonnull, attr_sentinel, attr_alloc_size,
    attr_malloc, attr_constructor, attr_destructor,
    attr_format, attr_error, attr_warning, attr_warn_unused_result,
    attr_noreturn, attr_nodiscard, attr_fallthrough, attr_no_unique_address,
    attr_pure, attr_const, attr_function_property, attr_gnu_inline, attr_designated_init, attr_unused,
    attr_deprecated, attr_unavailable, attr_assume, attr_operator, attr_opaque,
    attr_weak, attr_alias,
    attr_mode, attr_may_alias, attr_transparent_union, attr_vector_size;
// The attribute `name` (or its `__name__` spelling), or NULL.
const AttrDef *lookup_attr(const char *name, size_t len);
// True when `[[ns::name]]` names `a`; `ns` NULL is the unscoped form.
bool attr_in_ns(const AttrDef *a, const char *ns, size_t len);
// True for a vendor spelling: `__attribute__` (`bracketed` false) or a
// `gnu::`/`clang::` namespace.
bool attr_is_vendor_spelling(bool bracketed, const char *ns, size_t len);
// True when `a` has a `[[ ]]` spelling in some namespace.
bool attr_has_c23_spelling(const AttrDef *a);
// The namespace a warning suggests for `a`: "cccc::", "gnu::", "clang::" or
// "" (standard).
const char *attr_spelling_ns(const AttrDef *a);
// True when __has_attribute(name) reports the GNU attribute as recognized.
bool cc_has_attribute(const char *name, int len);
// A builtin name the parser accepts.
typedef struct {
    const char *name;
} BuiltinDef;
// True when __has_builtin(name) is supported by cccc.
bool cc_has_builtin(const char *name, size_t len);
// The sorted builtin table, for tests.
const BuiltinDef *builtin_table(size_t *n);
// The AttrCategory whose spelling preprocessed output uses, or -1 if unknown.
int attr_output_home(const char *name, size_t len);

//
// parse.c
//

bool is_flonum(Type *ty);
Node *new_cast(VirtualMachine *vm, Node *expr, Type *ty);
void  cc_reject_dependent(VirtualMachine *vm, Node *node);
Node *cc_find_dependent_call(Node *node);
// `val` of an ND_CAST to ty_comptime: unary `+` when zero.
enum { CC_OPEN_PROMOTE = 1, CC_OPEN_FLOATING };
Node *cc_retype(VirtualMachine *vm, Node *node);
Node *cc_unary_plus(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_unary_negate(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_unary_deref(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_unary_bitnot(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_member_ref(VirtualMachine *vm, Node *node, Token *tok);
void require_complete_value(VirtualMachine *vm, Node *node);
void require_value(VirtualMachine *vm, Node *node);
// Matches __builtin_<libm name>[f|l]; sets *row (table index) and *variant
// (0 double, 1 float, 2 long double), returns the argument count or 0.
int libm_builtin_lookup(const char *name, int len, int *row, int *variant);
// Folds a constant-argument call; false when it must stay a run-time call
// (domain/range error, signaling NaN).
bool libm_builtin_fold(int row, int variant, const double *args,
                       long double *out);
int64_t const_expr(VirtualMachine *vm, Token **rest, Token *tok);
// #1095: const_expr()'s own body, but surfacing sizeof/_Alignof-of-a-
// from_include-type provenance (Node.layout_ty/layout_is_align, #1031) to
// the caller instead of discarding it with the node -- see
// node_layout_const()/const_expr_layout()'s own comments (parse_analysis.c).
bool node_layout_const(Node *node, Type **out_ty, LayoutOp *out_align);
int64_t const_expr_layout(VirtualMachine *vm, Token **rest, Token *tok,
                          Type **out_ty, LayoutOp *out_align);
// As const_expr_layout, also giving the expression's own type.
int64_t const_expr_typed(VirtualMachine *vm, Token **rest, Token *tok,
                         Type **out_ty, LayoutOp *out_align, Type **expr_ty);
// #815/#816: shared duplicate/overlapping case-label check -- used by the
// switch-statement epilogue here and by the comptime reflection switch
// builders in reflection.c.
void check_case_conflict(VirtualMachine *vm, Type *cond_ty, Node *chain,
                         Node *c);
// A case label as the controlling expression's register holds it: converted to
// the promoted type, then sign- or zero-extended to 64 bits. Only an unsigned
// 64-bit switch (case_unsigned) orders its labels as unsigned.
long case_value(Type *cond_ty, int64_t v);
bool case_unsigned(Type *cond_ty);
static inline bool case_lt(bool is_unsigned, long a, long b) {
    return is_unsigned ? (unsigned long)a < (unsigned long)b : a < b;
}
bool node_int_const_fits(VirtualMachine *vm, Node *expr, Type *to);
Obj *parse(VirtualMachine *vm, Token *tok);
Scope *cc_parse_file_isolated(VirtualMachine *vm, Token *tok);
void debugger_reresolve_breakpoints(VirtualMachine *vm);
Obj *reuse_root(Obj *obj); // codegen_regalloc.c
void cc_leave_top_file_scope(
    VirtualMachine *vm); // #1001, parse.c -- see comment there
void cc_note_builtin_signature(VirtualMachine *vm, const char *name,
                               const Type *fn_ty, const char *file);
void cc_note_comptime_handle(VirtualMachine *vm, const void *p, int kind);
void cc_check_macro_arity(VirtualMachine *vm, MacroFn *pm, Token *tok,
                          int arg_count);
void cc_execute_attribute_macro(VirtualMachine *vm, MacroFn *pm, Token *tok,
                                AttrTarget *target, Node *args, int arg_count);
bool cc_add_member_hook(VirtualMachine *vm, Type *ty, const char *name,
                        Obj *fn);
Obj *cc_find_member_hook(VirtualMachine *vm, Type *ty, const Token *name);
Node *cc_member_hook_call(VirtualMachine *vm, Obj *hook, Node *recv, Node *args,
                          int argc, Token *name);
void cc_apply_attr_to_fn(VirtualMachine *vm, Obj *fn, const char *attr_text,
                         Token *site_tok);
// Expand a deferred ND_INIT_SPLICE node into positional ND_ASSIGN chains.
// Called by quote_substitute in relfection.c after the splice chain is
// resolved.
Node *node_expand_init_splice(VirtualMachine *vm, Node *splice, Node *chain);
// Compile-time constant evaluators (wrappers around the static
// eval/eval_double).
int64_t cc_eval(VirtualMachine *vm, Node *node);
bool cc_is_const_expr(VirtualMachine *vm, Node *node);
double cc_eval_double(VirtualMachine *vm, Node *node);

//
// type.c
//

extern Type *ty_void;
extern Type *ty_bool;
extern Type *ty_nullptr_t;

extern Type *ty_char;
extern Type *ty_short;
extern Type *ty_int;
extern Type *ty_long;

extern Type *ty_uchar;
extern Type *ty_schar;
extern Type *ty_ushort;
extern Type *ty_uint;
extern Type *ty_ulong;

// TY_LONG with is_long_long set: `long long`, same size as ty_long/ty_ulong
// but a distinct type.
extern Type *ty_llong;
extern Type *ty_ullong;

extern Type *ty_float;
extern Type *ty_double;
extern Type *ty_ldouble;
extern Type *ty_fcomplex;
extern Type *ty_dcomplex;
extern Type *ty_ldcomplex;

extern Type *ty_float16;
extern Type *ty_decimal32;
extern Type *ty_decimal64;
extern Type *ty_decimal128;

extern Type *ty_auto; // C23 type-inference sentinel

extern Type *ty_error;
extern Type *ty_comptime;

bool is_integer(Type *ty);
bool bitfield_is_unsigned(Type *ty);
bool node_is_wide_bitfield(const Node *n);
bool is_complex(Type *ty);
bool is_numeric(Type *ty);
bool is_float16(Type *ty);
// Hard error for any _Float16 value use (see TY_FLOAT16).
bool is_decimal(Type *ty);
bool type_native_only(Type *ty); // decimal or _BitInt(N>128): lowered, not run
int dec_width_code(Type *ty);  // 0/1/2 for _Decimal32/64/128, else -1
bool is_error_type(Type *ty);
bool is_dependent(const Type *ty);
bool is_wide_bitint(Type *ty); // _BitInt(N), N > 64 -- multi-word storage
                               // (defined in codegen_emit.c; also declared
                               // in codegen_internal.h for the codegen TU
                               // group)

// Wide _BitInt(N>64) runtime helpers (src/stdlib/wide_bitint.c). Little-
// endian word arrays, "words" = ceil(N/64), "width" = exact bit count N.
// Shared here (rather than duplicated per call site) so both the VM
// interpreter fast path (ops.c) and the parser's compile-time constant
// folder (parse_analysis.c, #1122) link against one declaration set.
void __cccc_bitint_trunc(uint64_t *dst, int words, int width);
void __cccc_bitint_add(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_sub(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_mul(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_sdiv(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_udiv(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_smod(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_umod(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_shl(uint64_t *dst, const uint64_t *a, long long shift,
                       int words, int width);
void __cccc_bitint_sshr(uint64_t *dst, const uint64_t *a, long long shift,
                        int words, int width);
void __cccc_bitint_ushr(uint64_t *dst, const uint64_t *a, long long shift,
                        int words, int width);
void __cccc_bitint_and(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_or(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                      int words, int width);
void __cccc_bitint_xor(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_not(uint64_t *dst, const uint64_t *a, int words, int width);
void __cccc_bitint_neg(uint64_t *dst, const uint64_t *a, int words, int width);
int __cccc_bitint_nonzero(const uint64_t *a, int words);
long long __cccc_bitint_cmp(const uint64_t *a, const uint64_t *b, int words,
                            int width, int is_signed);
void __cccc_bitint_extend(uint64_t *dst, const uint64_t *src, int words_src,
                          int width_src, int words_dst, int width_dst,
                          int is_signed_src);
void __cccc_bitint_from_i64(uint64_t *dst, long long val, int words, int width);
void __cccc_bitint_from_u64(uint64_t *dst, unsigned long long val, int words,
                            int width);
void __cccc_bitint_from_str(uint64_t *dst, const char *str, int base, int words,
                            int width);
long long __cccc_bitint_to_i64(const uint64_t *a, int words, int width,
                               int is_signed);
long long __cccc_bitint_to_double(const uint64_t *a, int words, int width,
                                  int is_signed);
void __cccc_bitint_from_double(uint64_t *dst, long long val_bits, int words,
                               int width, int is_signed);
// #1125: byte-granular bitfield access for a wide _BitInt storage unit --
// see src/stdlib/wide_bitint.c's own comment for why the scalar
// shift/mask idiom can't represent this.
void __cccc_bitfield_extract(uint64_t *dst, const unsigned char *base,
                             long long bit_off, int width, int words,
                             int is_signed);
void __cccc_bitfield_insert(unsigned char *base, const uint64_t *src,
                            long long bit_off, int width);

bool is_compatible(Type *t1, Type *t2);
bool is_compatible_qualified(Type *t1, Type *t2);
bool is_compatible_ignoring_atomic(Type *t1, Type *t2);
bool is_compatible_qualified_strict(Type *t1, Type *t2);
bool is_compatible_fn_redecl(Type *old_ty, bool old_def, Type *new_ty,
                             bool new_def);
bool token_is_from_include(VirtualMachine *vm, Token *tok);
bool types_same_layout(Type *a, Type *b);
Type *copy_type(VirtualMachine *vm, Type *ty);
// The tag identifier of a struct, union or enum Type, else NULL.
Token *type_tag_token(const Type *ty);
void type_assign(VirtualMachine *vm, Type *dst, const Type *src);
void node_assign(VirtualMachine *vm, Node *dst, const Node *src);
Node *node_clone(VirtualMachine *vm, const Node *src);
void obj_assign(VirtualMachine *vm, Obj *dst, const Obj *src);
void token_assign(VirtualMachine *vm, Token *dst, const Token *src);
bool is_keyword_name(const char *name, int len);

// Rewrites each bare backtick token of the comptime program into the call that
// builds its Token list.
Token *cc_lower_token_quotes(VirtualMachine *vm, Token *tok);
// Merges adjacent backtick pieces, as the preprocessor does for source.
void cc_join_adjacent_raw_text(VirtualMachine *vm, Token *tok);

struct TokCursor;
// The expansion pass adds each declaration to the comptime index.
void cc_comptime_index_decl(VirtualMachine *vm, Token *start, Token *last,
                            Token *eq_tok, bool is_definition);
void cc_comptime_index_body(VirtualMachine *vm, Token *brace, Token *close);
// Syntax macros: snapshot an input's macros when it is preprocessed, then
// expand the uses in every input before the parse.
void     cc_syntax_end_input(VirtualMachine *vm, int input, Token *first);
void     cc_expand_syntax_macros(VirtualMachine *vm, Token **input_tokens,
                                 int count);
// Expands one session unit or reloaded file. The registrations before `own`,
// its first (NULL: it made none), that apply to `input` are active from its
// start.
void     cc_expand_syntax_session(VirtualMachine *vm, int input, Token **tok,
                                  SyntaxReg *own);
// The common scope and one per input for what pre-parse comptime code declares.
void cc_ensure_preparse_seeds(VirtualMachine *vm, int count);
typedef struct {
    Obj   *globals;
    Scope *scope;
    bool   recording;
} CcGeneration;
void   cc_generation_begin(VirtualMachine *vm, CcGeneration *g);
Token *cc_generation_end(VirtualMachine *vm, const CcGeneration *g,
                         Token *site);
const char   *cc_syntax_what(SyntaxReg *reg);
ExpansionKind cc_syntax_expansion(SyntaxReg *reg);
MacroFn *cc_syntax_case_fn(VirtualMachine *vm, SyntaxReg *reg);
// Captures of a compiled pattern, in the order written; names have no '$'.
int         cc_syntax_capture_count(struct SyntaxPattern *p);
const char *cc_syntax_capture_name(struct SyntaxPattern *p, int index);
int         cc_syntax_capture_index(struct SyntaxPattern *p, Token *name);
Token   *cc_run_syntax_case(VirtualMachine *vm, MacroFn *pm, SyntaxReg *reg,
                            Token *site, long long *args, int count);
// The innermost guest callback running on this thread, to compare.
const void *cc_callback_frame(void);
// Joins adjacent string literals and backtick pieces, as preprocessing does.
void cc_join_adjacent_literals(VirtualMachine *vm, Token *tok);
bool is_reflect_struct(const Type *ty, const char *name);

// A copy of `tok` alone, for handing a source token to comptime code; its
// `next` would otherwise reach the rest of the file.
Token *cc_one_token_list(VirtualMachine *vm, Token *tok);
void cc_stamp_token_state(VirtualMachine *vm, Token *tok);
void obj_set_asm_label(VirtualMachine *vm, Obj *o, char *value);
void obj_set_deprecated_msg(VirtualMachine *vm, Obj *o, char *value);
void obj_set_rel(VirtualMachine *vm, Obj *o, Relocation *value);// `ty` without its address space: the type of a private temporary that holds a
// value read from global/local/constant memory.
// The type of an rvalue: `ty` without const/volatile/restrict/_Atomic or an
// address space. NULL, error and array types come back unchanged.
Type *unqualified(VirtualMachine *vm, Type *ty);
// A flexible struct initialised by a global/static is realized as a clone whose
// tail has a concrete length; this returns the declared `T tail[]` type.
Type *flexible_declared_type(Type *ty);
Type *pointer_to(VirtualMachine *vm, Type *base);
Type *func_type(VirtualMachine *vm, Type *return_ty);
bool  type_is_incomplete(Type *ty);
Type *array_of(VirtualMachine *vm, Type *base, int size);
int type_alignof(Type *ty);
Node *promote_operand(VirtualMachine *vm, Node *n);
// Reports `msg` at `n` when it is a source-level comma, a call result or a cast
// (or a member of one): a value, not an lvalue.
void reject_rvalue(VirtualMachine *vm, Node *n, const char *msg);
enum { LV_NO_BITFIELD = 1, LV_TEMP_COMMA = 2, LV_NO_ARRAY = 4 };
bool node_is_lvalue(Node *n, int flags);
Type *vla_of(VirtualMachine *vm, Type *base, Node *expr);
// #973 follow-up: true if ty is TY_VLA, or a chain of TY_PTR/TY_ARRAY whose
// eventual base is TY_VLA (e.g. `int (*)[n]`) -- used to detect a local
// whose C declarator reads a runtime-only variable and so can't be hoisted
// to the top of its function. See Obj.deferred_vla_ptr_init (cccc.h).
bool type_contains_vla(Type *ty);
bool type_vla_extent_impure(Type *ty);
Type *default_promoted(Type *p);
int knr_unpromoted_param(Type *proto, Type *def);
Type *knr_param_passed_type(Obj *fn, Type *def_ty, Obj *param,
                            Type *call_param);
bool type_has_unspecified_vla(Type *ty);
Type *enum_type(VirtualMachine *vm);
Type *struct_type(VirtualMachine *vm);
Type *union_type(VirtualMachine *vm);
Type *block_type(VirtualMachine *vm, Type *return_ty, Type *params);
// #994: size-aware block descriptor layout. A capture's slot is 8 bytes
// (a scalar value, a __block heap-box pointer, or a TY_VLA's placeholder
// pointer) or align_to(cap->ty->size, 8) for a wider by-value aggregate --
// no longer a flat one-slot-per-capture array. codegen.c uses these
// instead of re-deriving the layout so parse.c's descriptor-local size and
// codegen.c's slot addressing can never drift apart.
long cc_block_capture_offset(Obj *block_fn, int idx);
long cc_block_desc_size(Obj *block_fn);
void cc_block_add_capture(VirtualMachine *vm, Node *lit, Obj *var);
Type *complex_type_for(VirtualMachine *vm, Type *base);
void  complete_type_copies(VirtualMachine *vm, Type *ty);
Type *bitint_type(VirtualMachine *vm, Token *tok, int width, bool is_unsigned);
void add_type(VirtualMachine *vm, Node *node);

typedef enum {
    AGGR_ASSIGN,
    AGGR_INIT,
    AGGR_RETURN,
    AGGR_CAST,
    AGGR_ARG, // only through cc_defer_conversion
} AggrConv;

// `from` may convert to `to` when neither is a struct or union, or both are
// and the two are compatible. An unexpanded macro call passes: its type is a
// placeholder.
bool aggregate_compatible(VirtualMachine *vm, Node *from, Type *to);
// Reports the diagnostic and returns false when it may not.
bool check_aggregate_conversion(VirtualMachine *vm, Node *from, Type *to,
                                Token *tok, AggrConv conv);
void warn_implicit_conversion(VirtualMachine *vm, Node *expr, Type *to,
                              Token *tok);
// A comptime call is converted and checked only once it expands: this returns
// `expr` unchanged unless it is dependent, and cc_settle_conversion finishes.
Node *cc_defer_conversion(VirtualMachine *vm, Node *expr, Type *to,
                          AggrConv conv, int arg);
Node *cc_settle_conversion(VirtualMachine *vm, Node *cast);

//
// parse_postfix.c: the call checker shared by the parser, MakeFuncCall and the
// Quote() splice recheck
//

typedef struct CallCheck {
    Type *fn_ty;
    Type *param_ty; // next unconsumed parameter
    int   index;    // 1-based number of the next argument, for diagnostics
    bool  deferred; // a $@k splice placeholder defers the rest
} CallCheck;

Type *call_fn_type(Node *fn);
void call_check_begin(CallCheck *cc, Type *fn_ty);
Node *call_check_arg(VirtualMachine *vm, CallCheck *cc, Node *arg, Token *tok);
void call_check_end(VirtualMachine *vm, CallCheck *cc, Token *tok, Node *tail);
void call_validate(VirtualMachine *vm, Node *fn, Type *ty, Node *args,
                   Token *tok);
void cc_validate_call(VirtualMachine *vm, Node *call);
// Finishes a classification builtin whose argument was a comptime call.
Node *cc_retype_fpclass(VirtualMachine *vm, Node *call);
// parse_tgmath.c
Node *parse_builtin_tgmath(VirtualMachine *vm, Token **rest, Token *tok);
Node *cc_retype_tgmath(VirtualMachine *vm, Node *call);
Node *call_finish(VirtualMachine *vm, Node *fn, Type *ty, Node *args,
                  Token *tok, bool deferred, bool ret_buffer);

//
// unicode.c
//

int encode_utf8(char *buf, uint32_t c);
bool try_decode_utf8(char **new_pos, char *p, uint32_t *out);
bool is_ident1(uint32_t c);
bool is_ident2(uint32_t c);
void cc_asm_passthru_flush(VirtualMachine *vm);
void cc_asm_passthru_add_file_asm(VirtualMachine *vm, const char *text);
int display_width(VirtualMachine *vm, char *p, int len);
int caret_padding(VirtualMachine *vm, char *line, int len, char *buf, int cap);

//
// arena.c
//

void arena_init(Arena *arena, size_t default_block_size);
void *arena_alloc(Arena *arena, size_t size);
void arena_destroy(Arena *arena);

//
// vm_mem.c - Virtual memory reserve/commit for VM segments
//

// Reserve a virtual range of 'bytes' bytes (no physical pages committed).
// Returns NULL on failure.
void *cccc_vm_reserve(size_t bytes);

// Commit 'len' bytes at offset 'off' from 'base'.  Pages are zero-filled by
// the OS.  'off' and 'len' are rounded to the system page size internally.
// Returns 0 on success, -1 on failure.
int cccc_vm_commit(void *base, size_t off, size_t len);

// Release a virtual range previously returned by cccc_vm_reserve.
void cccc_vm_release(void *base, size_t bytes);

//
// vm.c - Segment allocation / growth helpers (used by codegen, ops, reflect)
//

// Allocate (reserve + initial commit) all four VM segments using poolsize /
// poolsize_max from the CCCC struct.  Initialises all derived segment pointers.
void vm_alloc_segments(VirtualMachine *vm);

// Ensure the text segment has at least 'num_words' words committed.
// Returns 0 on success, -1 when the reservation cap is reached.
int vm_text_ensure_count(VirtualMachine *vm, Pc num_words);

// Ensure 'needed' more bytes are available in the data segment starting from
// the current data_ptr.  Returns 0 on success, -1 at cap.
int vm_data_ensure(VirtualMachine *vm, long long needed);

// Copy the thread-local variables added since the last sync into the main
// thread's segment. The segment never moves.
void cc_tls_sync(VirtualMachine *vm);

// Lays out a comptime-program thread-local in the comptime TLS template.
void cc_comptime_tls_alloc(VirtualMachine *vm, Obj *var);

// Bytes from `p` to the end of the data holding it (the emitted segment, or its
// headroom slot), or 0 when `p` is in neither.
size_t cc_data_left(const VirtualMachine *vm, const void *p);

// Give back the thread-local bytes and headroom slots a refused unit added.
void cc_storage_rollback(VirtualMachine *vm, size_t tls_size, int slots);

// Report a use of `var`, declared incomplete earlier, that cannot be given the
// size its type now has.
_Noreturn void cc_unsized_error(VirtualMachine *vm, Token *tok, Obj *var);

// The VM heap allocator (heap_alloc.c). Its bookkeeping is in host memory, so
// nothing guest code writes can reach it.
typedef struct {
    char     *base;      // start of the block
    size_t    size;      // bytes the block holds
    size_t    requested; // bytes the allocation asked for
    int       kind;      // AllocKind
    bool      canary;    // a rear canary follows the requested bytes
    bool      freed;     // released, but kept out of reuse (uaf, tagging)
    long long pc;        // text offset of the allocating instruction
} HeapBlockInfo;

// An allocator over `bytes` at `base`, or NULL when out of host memory.
HeapAlloc *heap_alloc_create(char *base, size_t bytes);
void       heap_alloc_destroy(HeapAlloc *a);
// A block of `bytes`, 16-byte aligned or `align` (a power of two), or NULL
// when the heap has no run that large.
void *heap_alloc_alloc(HeapAlloc *a, size_t bytes, size_t align, int kind,
                       long long pc);
// False when `p` is not the start of a live block.
bool heap_alloc_free(HeapAlloc *a, void *p);
// The live block containing `p`, interior pointers included.
bool heap_alloc_find(HeapAlloc *a, const void *p, HeapBlockInfo *out);
// Keeps the block and records `bytes` as its size when it fits.
bool heap_alloc_resize(HeapAlloc *a, void *p, size_t bytes);
// Records that the live block at `p` carries a rear canary.
void heap_alloc_set_canary(HeapAlloc *a, void *p, bool on);
// Marks the live block at `p` released by the program, yet still owned.
void heap_alloc_set_freed(HeapAlloc *a, void *p);
// Calls `fn` for every live block, lowest address first.
void heap_alloc_each(HeapAlloc *a, void (*fn)(const HeapBlockInfo *, void *),
                     void *user);

// Grow the stack segment downward to accommodate 'slots_needed' more slots
// below the current stack_base.  Updates stack_base on success.
// Returns 0 on success, -1 when the reservation floor is reached.
int vm_stack_grow(VirtualMachine *vm, int slots_needed);

#define STACK_GUARD_SIZE 16

#define WATCHPOINT_CHECK(vm, addr, size, kind)                                 \
    do {                                                                       \
        if ((vm)->flags & CCCC_ENABLE_DEBUGGER)                                \
            cc_debug_check_watchpoint((vm), (addr), (size), (kind));           \
    } while (0)

static inline int check_stack_overflow(VirtualMachine *vm, int slots_needed) {
    if (vm->sp - slots_needed - STACK_GUARD_SIZE < vm->stack_base) {
        if (vm_stack_grow(vm, slots_needed + STACK_GUARD_SIZE) == 0)
            return 0;
        printf("\n========== STACK OVERFLOW ==========\n");
        printf("Stack space exhausted\n");
        printf("Requested:  %d slots (%d bytes)\n", slots_needed,
               slots_needed * (int)sizeof(long long));
        printf("Available:  %ld slots (%ld bytes)\n",
               (long)(vm->sp - vm->stack_base),
               (long)(vm->sp - vm->stack_base) * (long)sizeof(long long));
        printf("PC:         %u\n", vm->pc);
        printf("====================================\n");
        return -1;
    }
    return 0;
}

long long cccc_rt_dlopen(VirtualMachine *vm, const char *path, int mode);
long long cccc_rt_dlsym(VirtualMachine *vm, long long handle_token,
                        const char *symbol);
long long cccc_rt_dlclose(VirtualMachine *vm, long long handle_token);
long long cccc_rt_dlerror(VirtualMachine *vm);
int cccc_ffi_name_in_list(char **list, int count, const char *name);
DynamicSymbol *cccc_find_dynamic_symbol(VirtualMachine *vm, long long token);
// Describes the by-value structs a call through `fn_ty` with `args` moves;
// returns the 1-based index into compiler.ffi_sigs, or 0 when there are none.
int cc_ffi_sig_for_call(VirtualMachine *vm, Type *fn_ty, Node *args);
// Warns for each argument that converts a function's address to a type other
// than a function pointer, which reaches host function `callee` uncallable.
void cc_ffi_warn_converted_functions(VirtualMachine *vm, Node *args,
                                     const char *callee);

// A cif prepared once per call shape. `pad_before[i]` (NULL when `npad` is 0)
// puts a dummy word ahead of argument i; see ffi_cif_cache.c.
typedef struct {
    ffi_cif    cif;
    ffi_type **arg_types;
    bool      *pad_before;
    int        npad;
    bool       needs_ld_scratch;
} FfiCifEntry;

// NULL after reporting a prep failure. The caller holds the GIL.
FfiCifEntry *cc_ffi_cif_get(VirtualMachine *vm, int nargs, int nfixed,
                            int is_variadic, uint64_t double_mask,
                            uint64_t float_mask, int returns_double,
                            int returns_float, const FfiSig *sig);
void cc_ffi_cif_cache_free(VirtualMachine *vm);

// The host pointer for a value passed where a host function takes `proto`: a
// guest function becomes a closure, a token its host address, anything else
// passes through. Returns -1 after reporting a refusal. The caller holds the
// GIL.
int cc_ffi_callback_arg(VirtualMachine *vm, long long value,
                        const FfiCallback *proto, const char *passed_to,
                        void **out);
// The guest function value a closure's code address wraps, else `value`.
long long cc_ffi_closure_guest_fn(VirtualMachine *vm, long long value);
// The entry of the guest function `value` names, a byte offset or a closure
// handed back by the host; CCCC_INVALID_PC for anything else.
Pc cc_guest_fn_entry(VirtualMachine *vm, long long value);
// Reads and clears this thread's "a closure's guest function faulted" latch.
bool cc_ffi_callback_take_fault(void);
// Retires the VM's closures, waiting up to CCCC_ENDED_GRACE_MS for callbacks
// still running on other threads; a later call of one never enters the VM.
void cc_ffi_closures_free(VirtualMachine *vm);
// Counts a host thread into the VM from outside it, so teardown waits for it;
// NULL once teardown has begun.
typedef struct CallbackGate CallbackGate;
CallbackGate *cc_ffi_gate_enter(VirtualMachine *vm);
void          cc_ffi_gate_leave(CallbackGate *gate);
bool          cc_ffi_gate_closed(CallbackGate *gate);
// How long teardown waits for a thread still running, or blocked, in the VM.
#define CCCC_ENDED_GRACE_MS 200

// `release_gil` marks a function from a host library (-l, dlsym), called
// without the GIL so the library's threads can call back meanwhile.
// `verdict` caches the policy's view of the callee (NULL works it out).
int cccc_call_native_function(VirtualMachine *vm, void *func_ptr,
                              const char *name, long long *args,
                              int actual_nargs, uint64_t double_arg_mask,
                              uint64_t float_arg_mask, int returns_double,
                              int returns_float, int is_variadic,
                              int num_fixed_args, const FfiSig *sig,
                              bool release_gil, FfiVerdict *verdict);
VirtualMachine *cccc_current_ffi_vm(void);
void cccc_ffi_vm_reset(void);

// Returns the number of mutexes currently held by the active VM thread.
// Used by race detection in ops.c; implemented in stdlib/pthread.c.
int cccc_thread_held_lock_count(VirtualMachine *vm);

// Synchronously call a guest function-pointer VALUE (a byte offset into
// vm->text_seg, or an FFI token for a registered host function taken as a
// value) from host code running inside a native call on this thread with the
// GIL held: qsort/bsearch comparators, call_once and TSS destructors, and the
// ffi_closure trampolines of ffi_closure.c. Not for an async signal handler
// or a context with no live vm_eval on the C stack; after cc_run_at(main) has
// returned, run the handler with cc_run_at/cc_run_at1 instead.
//
// cccc_call_guest_callback takes up to 8 integer/pointer arguments and
// returns REG_A0 in *out_ival. Both return -1 when fn_value is not callable
// or the guest function faults.
void cccc_msan_unpoison_callback_args(const long long *args, int nargs);
int cccc_call_guest_callback(VirtualMachine *vm, long long fn_value,
                             const long long *args, int nargs,
                             long long *out_ival);

// Arguments for cccc_call_guest_function, laid out as a guest call places
// them: the first 8 positions in integer or float registers by class,
// positions 8 and up as raw words (a float as its 32 bits) in `stack`.
typedef struct {
    long long        ints[8];
    double           flts[8];
    bool             f32[8];
    const long long *stack;
    int              nints, nflts, nstack;
} CcGuestArgs;

// A guest function (fn_value a byte offset) with any scalar arguments. The
// integer return is REG_A0, the float return FREG_A0 widened to double.
int cccc_call_guest_function(VirtualMachine *vm, long long fn_value,
                             const CcGuestArgs *a, long long *out_ival,
                             double *out_fval);

// Runs `entry` as a complete, non-nested top-level VM execution cycle (same
// machinery as cc_run_at) with a single pointer argument in REG_A0 --
// i.e. matching a void (*)(void *) signature. Used from
// cccc_pthread_run_main_tss_destructors (stdlib/pthread.c) to invoke TSS/
// pthread-key destructors after pthread_exit() on the main thread, a
// post-GIL-release context where cccc_call_guest_callback above cannot be
// used. See its definition in vm.c for the full rationale.
int cc_run_at1(VirtualMachine *vm, Pc entry, void *arg);

// Called once, right after cc_run_at(main) returns in cc_run (vm.c), before
// atexit handlers/destructors run. Drains TSS/pthread-key destructors for
// the main thread's ThreadRecord, but ONLY if pthread_exit() was actually
// called by main -- a plain `return` from main() must NOT run them (matches
// glibc; see docs/native.md's <threads.h> row). No-op if pthread_exit()
// was never called on the main thread. Implemented in stdlib/pthread.c
// (stubbed out under _WIN32, same as the rest of that file).
void cccc_pthread_run_main_tss_destructors(VirtualMachine *vm);

// VM-heap-aware allocator primitives (ops.c, part of vm.c's translation
// unit) -- back both the MALC/MALCA/MFRE opcodes (direct
// malloc/aligned_alloc/free calls, routed here by codegen's
// is_extern_func_name special-casing) AND the cccc_ffi_* wrappers in
// stdlib.c that a bare malloc/free/calloc/realloc/aligned_alloc
// value resolves to when taken as a function pointer and
// called indirectly (#865) -- that indirect path bypasses codegen's
// syntactic routing entirely, so it needs these as plain callable functions
// rather than only as register-based opcode glue. cccc_vm_heap_calloc/
// realloc are built from cccc_vm_heap_malloc/free rather than
// extracted from their opcode counterparts (op_CALC_fn/op_REALC_fn), which
// remain untouched.
void *cccc_vm_heap_malloc(VirtualMachine *vm, long long requested_size);
void *cccc_vm_heap_malloc_aligned(VirtualMachine *vm, long long requested_size,
                                  size_t alignment);
int cccc_vm_heap_free(VirtualMachine *vm, void *ptr);
void *cccc_vm_heap_calloc(VirtualMachine *vm, long long nmemb, long long size);
void *cccc_vm_heap_realloc(VirtualMachine *vm, void *ptr, long long new_size);

//
// hashmap.c
//

void *hashmap_get(HashMap *map, const char *key);
void *hashmap_get2(HashMap *map, const char *key, int keylen);
void hashmap_put(HashMap *map, const char *key, void *val);
void hashmap_put2(HashMap *map, const char *key, int keylen, void *val);
void hashmap_delete(HashMap *map, const char *key);
void hashmap_delete2(HashMap *map, const char *key, int keylen);

// Borrowed key HashMap functions (keys are NOT copied; caller must ensure
// lifetime)
void hashmap_put2_borrowed(HashMap *map, const char *key, int keylen,
                           void *val);
void hashmap_put_borrowed(HashMap *map, const char *key, void *val);

// Deinitialize a HashMap: free all owned string keys and the bucket array.
// The HashMap struct itself is NOT freed.
void hashmap_deinit(HashMap *map);
void hashmap_deinit_borrowed(HashMap *map);

// Snapshot/restore: deep-clone a HashMap's bucket array and owned string
// keys so it can be rolled back after a sub-pass that must not leak #define
// changes. Values are shared with the original (arena-allocated). Restore
// (and discard the pass's additions) with hashmap_restore().
HashMap hashmap_snapshot(const HashMap *map);
void hashmap_restore(HashMap *map, HashMap snapshot);

// Integer key HashMap functions (avoid overhead of snprintf/strdup)
void *hashmap_get_int(HashMap *map, long long key);
void hashmap_put_int(HashMap *map, long long key, void *val);
void hashmap_delete_int(HashMap *map, long long key);
// HashMap iteration
// Callback function type for iteration
// Return 0 to continue iteration, non-zero to stop
typedef int (*HashMapIterator)(char *key, int keylen, void *val,
                               void *user_data);

void hashmap_foreach(HashMap *map, HashMapIterator iter, void *user_data);

//
// generate_stdlib.c
//

long long wrap_strlen(long long s);
long long wrap_strcmp(long long s1, long long s2);
long long wrap_strncmp(long long s1, long long s2, long long n);
long long wrap_memcmp(long long s1, long long s2, long long n);
long long wrap_fread(long long ptr, long long size, long long nmemb,
                     long long stream);
long long wrap_fwrite(long long ptr, long long size, long long nmemb,
                      long long stream);

//
// codegen.c
//

void gen_function(VirtualMachine *vm, Obj *fn);
void cc_free_local_sets(VirtualMachine *vm, Obj *prog);
void gen(VirtualMachine *vm, Obj *prog);
// Note: gen_expr is now static in codegen.c with signature:
// static void gen_expr(VirtualMachine *vm, Node *node, int dest_reg);

//
// vm.c
//

int vm_eval(VirtualMachine *vm);
int cccc_vm_eval_dispatch(VirtualMachine *vm, volatile Pc *current_pc);
#define CCCC_HOST_SIGNAL_RC (-4096)
int cccc_set_guest_signal_action(VirtualMachine *vm, int sig, int action);
void cc_vm_profile_enable(VirtualMachine *vm);
// Start-of-run reset of the registered host data slots.
void cccc_reset_run_state(VirtualMachine *vm);

// Runs the function at `entry` as comptime code, nested in whatever the VM is
// doing (on top of a live session's frames, else on a fresh stack), and
// returns vm_eval's result. `setup` runs once the stack is positioned, to
// load arguments. `*ret` gets the value in REG_A0; the VM's own registers,
// stack and current function are restored afterwards. A compile error that
// unwinds out of the run (to vm->error_jmp_buf) is held back and reported in
// `*failed`: the caller restores its own state and then jumps there.
typedef void (*CcRunSetup)(VirtualMachine *vm, void *data);
int cc_run_comptime(VirtualMachine *vm, Pc entry, CcRunSetup setup,
                    void *setup_data, long long *ret, bool *failed);

typedef struct ExecState {
    long long  regs[32];
    FReg       fregs[32];
    Pc         pc;
    long long *bp;
    long long *sp;
    long long  cycle;
    long long *initial_sp;
    long long *initial_bp;
    long long *stack_seg;
    long long *stack_base;
    size_t     stack_committed;
    HeapMarks          heap_marks;
    FrameAllocs        frame_allocs;
    unsigned long long frame_epoch_counter;
    FrameEpochs        frame_epochs;
    ShadowStack        cfi_shadow;
    HashMap            live_epochs;
    HashMap            stack_ptr_epochs;
    StackIntervals     stack_intervals;
    ComptimeFrames     comptime_frames;
    FrameRecords       frame_records;
    int                comptime_depth;
    jmp_buf           *error_jmp_buf;
} ExecState;

void cccc_exec_state_save(VirtualMachine *vm, ExecState *state);
void cccc_exec_state_restore(VirtualMachine *vm, const ExecState *state);
int cccc_exec_state_alloc_stack(VirtualMachine *vm, ExecState *state);
void cccc_exec_state_release_stack(VirtualMachine *vm, ExecState *state);
// Reclaims the heap marks of a worker whose frames were abandoned without
// LEV3 (pthread_exit, thrd_exit).
void cccc_heap_marks_unwind_thread(VirtualMachine *vm);
void cccc_exec_state_prepare_call(VirtualMachine *vm, ExecState *state,
                                  Pc entry, long long arg);

// The running thread's share of the VM, kept while it waits without the GIL.
typedef struct {
    ExecState     exec;
    ThreadRecord *active_thread;
    char         *tls_seg;
    size_t        tls_size;
    unsigned      gil_takes; // vm->gil_takes when the GIL was let go
} GilPause;

// A call into a host library made without the GIL, so library threads can
// call back into the program while it runs (pthread.c).
typedef struct CcHostCall {
    VirtualMachine    *vm;
    GilPause           pause;
    struct CcHostCall *outer;
} CcHostCall;
void cccc_host_call_begin(VirtualMachine *vm, CcHostCall *call);
void cccc_host_call_end(VirtualMachine *vm, CcHostCall *call);
// This thread's host call into `vm` in progress without the GIL, or NULL.
CcHostCall *cccc_host_call_current(VirtualMachine *vm);
// Runs guest function `fn_value` on a host thread with no guest frame (a
// library's own thread), giving the thread a stack and thread-local storage
// of its own on first use. Returns cccc_call_guest_function's result.
int cccc_pthread_call_adopted(VirtualMachine *vm, long long fn_value,
                              const CcGuestArgs *a, long long *out_ival,
                              double *out_fval);
// Marks the adopted threads blocked inside a callback: they never run in the
// VM again. Call with the GIL held.
void cccc_pthread_orphan_adopted(VirtualMachine *vm);
// At teardown's request (vm->teardown_stop), a thread running guest code
// lets the GIL go and never runs in the VM again. Returns on main.
void cccc_pthread_stop_for_teardown(VirtualMachine *vm);
// Detaches `vm`'s adopted threads, freeing the stacks of all but the orphaned.
void cccc_pthread_release_adopted(VirtualMachine *vm);
void cccc_gil_init(VirtualMachine *vm);
void cccc_gil_destroy(VirtualMachine *vm);
void cccc_gil_abandon(VirtualMachine *vm);
void cccc_gil_acquire(VirtualMachine *vm);
void cccc_gil_release(VirtualMachine *vm);
// For a caller inside cccc_unwind_hold_begin/end.
void cccc_gil_acquire_held(VirtualMachine *vm);
void cccc_gil_release_held(VirtualMachine *vm);
void cccc_gil_release_to(VirtualMachine *vm, int depth);
bool cccc_gil_held(const VirtualMachine *vm);
// After releasing the GIL with vm->gil_takes at `takes`: returns once no
// thread waits for it, or one has taken it.
void cccc_gil_let_waiter_in(VirtualMachine *vm, unsigned takes);
bool cccc_gil_try_acquire(VirtualMachine *vm);
// Brackets host-side work on a VM whose guest threads outlive it (a REPL
// session): no thread runs inside, and main gets its execution state back.
// Enter returns false, and leave then does nothing, when the caller already
// holds the GIL.
bool cccc_main_enter(VirtualMachine *vm);
void cccc_main_leave(VirtualMachine *vm, bool entered);
// begin returns this thread's hold, which end_on takes back without a
// second thread-local lookup.
typedef struct CcUnwindHold CcUnwindHold;
CcUnwindHold *cccc_unwind_hold_begin(void);
void          cccc_unwind_hold_end(void);
void          cccc_unwind_hold_end_on(CcUnwindHold *hold);

// A signal handler asks its thread to leave guest code through `jump`. It runs
// at the thread's next VM dispatch poll, where no host code is mid-way
// through, or when the hold ends. Returns:
enum {
    CCCC_UNWIND_QUEUED,  // `jump` runs at the next poll
    CCCC_UNWIND_HELD,    // inside a hold: `jump` runs when it ends
    CCCC_UNWIND_OVERDUE, // an earlier request was never taken, so the thread
                         // is stuck in host code and the caller must jump
};
int cccc_unwind_request(void (*jump)(void));
// Drops the thread's request, if any.
void cccc_unwind_cancel(void);
// The dispatch poll: the pending jump if it may run now.
void (*cccc_unwind_take(void))(void);
extern volatile sig_atomic_t _cccc_unwind_pending;

// State a longjmp out of cc_run_at (a failed Assert or a timeout) can leave
// stale, snapshotted before each harness setjmp and restored where it lands.
// Host resources a callback held (qsort scratch) are not recoverable.
//
// A callback wrapper that parks per-call state in a thread-local slot (qsort's
// comparator) pushes the slot's old value here and pops it
// after the host call. A guest longjmp out of the callback skips the pop, so
// the unwind restores every entry newer than the landing pad.
typedef struct CcSlotSave CcSlotSave;
struct CcSlotSave {
    CcSlotSave   *previous;
    void         *slot;
    size_t        size;
    unsigned char saved[sizeof(long long)];
};

extern _Thread_local CcSlotSave *cccc_slot_saves;

static inline void cccc_slot_save_push(CcSlotSave *e, void *slot, size_t size) {
    e->slot     = slot;
    e->size     = size;
    e->previous = cccc_slot_saves;
    memcpy(e->saved, slot, size);
    cccc_slot_saves = e;
}

static inline void cccc_slot_save_pop(CcSlotSave *e) {
    memcpy(e->slot, e->saved, e->size);
    cccc_slot_saves = e->previous;
}

// A wrapper's slots: the guest function value and the fault latch.
typedef struct {
    CcSlotSave value, faulted;
} CcCallbackSlots;

static inline void cccc_callback_slots_enter(CcCallbackSlots *s,
                                             long long *value_slot,
                                             long long value, int *faulted_slot) {
    cccc_slot_save_push(&s->value, value_slot, sizeof *value_slot);
    cccc_slot_save_push(&s->faulted, faulted_slot, sizeof *faulted_slot);
    *value_slot   = value;
    *faulted_slot = 0;
}

// Restores both slots; returns whether a callback faulted.
static inline int cccc_callback_slots_leave(CcCallbackSlots *s) {
    int faulted = *(int *)s->faulted.slot;
    cccc_slot_save_pop(&s->faulted);
    cccc_slot_save_pop(&s->value);
    return faulted;
}

typedef struct {
    int         gil_depth;
    uint32_t    flags;
    int         single_step;
    int         step_over;
    int         step_out;
    Pc          step_over_return_addr;
    long long  *step_out_bp;
    int         debugger_attached;
    void       *callback_frame;
    void       *eval_landing;
    CcSlotSave *slot_saves;
} CcUnwindPoint;

void cccc_unwind_point_save(VirtualMachine *vm, CcUnwindPoint *p);
void cccc_unwind_point_restore(VirtualMachine *vm, const CcUnwindPoint *p);
// Only the flags and debugger fields the unwind point holds.
void cccc_unwind_point_restore_state(VirtualMachine       *vm,
                                     const CcUnwindPoint *p);

// A guest longjmp whose target is outside the innermost guest callback
// (cccc_call_guest_callback_ex) leaves the callback and every native frame
// between it and the vm_eval that made the native call: the host frames are
// abandoned with a C longjmp to that vm_eval's landing pad. Returns 0 when the
// target stays inside the callback (or there is none), -1 when no vm_eval
// encloses the callback; does not return when it unwinds.
int  cccc_callback_longjmp_leave(VirtualMachine *vm, long long *target_bp);
// Drops the callback/landing/slot chains after a compile error longjmps out of
// running guest code, so no later longjmp reads the abandoned frames.
void cccc_callback_chains_abandon(void);

void cccc_slot_saves_unwind_to(CcSlotSave *head);

// host_signal.c: one landing pad per vm_eval call.
// Takes down the host fault handlers and eval landings of frames the calling
// thread leaves without returning through them.
void  cccc_host_signal_unwind_thread(void);
void *cccc_eval_landing_current(void);
void  cccc_eval_landing_set(void *landing);
_Noreturn void cccc_eval_landing_jump(void *landing);
void           cccc_ffi_vm_set(VirtualMachine *vm);

// Marks the calling guest thread as ending (a failed Assert or pthread_exit).
// While set, cccc_call_guest_callback_ex skips new callbacks and abandons
// running ones, so the whole thread unwinds rather than just the innermost
// callback. The thread clears it once its start function has returned.
void cccc_thread_exit_begin(void);
bool cccc_thread_exiting(void);
void cccc_thread_exit_end(void);

//
// debug.c: the debugger engine
//

#define DBG_MAX_FRAMES 1024

typedef struct {
    long long *bp;  // NULL: function paused at its entry, frame not created yet
    Pc         pc;  // outer frames: the call instruction
    Obj       *fn;
    long long  ret; // return address (0 at the root of a vm_eval)
} DbgFrame;

void  cc_debug_init(VirtualMachine *vm);
void  cc_debug_stop(VirtualMachine *vm, const DbgStop *why);
int   cc_debug_run(VirtualMachine *vm);
int   cc_debug_check_breakpoint(VirtualMachine *vm);
int   cc_debug_check_watchpoint(VirtualMachine *vm, void *addr, int size,
                                int access_type);
Obj  *cc_debug_function_at(VirtualMachine *vm, Pc pc);
int   cc_debug_frames(VirtualMachine *vm, DbgFrame *out, int max);
// Frame `frame`, or -1 with a diagnostic on stderr.
int   cc_debug_frame_at(VirtualMachine *vm, int frame, DbgFrame *out);
// The selected frame's bp and function; either output may be NULL.
void  cc_debug_active_frame(VirtualMachine *vm, long long **bp, Obj **fn);
void *cc_debug_symbol_address(VirtualMachine *vm, DebugSymbol *sym);
// False, with a diagnostic, once a host fault has ended execution.
bool  cc_debug_can_resume(VirtualMachine *vm, const char *what);
int   cc_debug_run_wrapper(VirtualMachine *vm, Obj *fn, long long *ival,
                           double *fval, const long long *a0);
// Runs the [[cleanup]] handlers frames 0..last_frame owe (or, with `run`
// false, warns about them); -1 when one fails.
int   cc_debug_finish_frames(VirtualMachine *vm, int last_frame, bool run);
// Text, data, heap or stack: the bounds dump.c checks before dereferencing.
int   cc_is_valid_vm_address(VirtualMachine *vm, void *addr);
bool  cc_pc_in_replaced_body(VirtualMachine *vm, Pc pc);
void  cc_build_source_index(VirtualMachine *vm);
FrameRecord *cc_find_frame_record(VirtualMachine *vm, long long *bp);
void  cc_apply_frame_op(VirtualMachine *vm);

// A safe-point request (--watch reload): set from any thread or a signal
// handler; the dispatch loop runs the safe_point hook.
extern volatile sig_atomic_t cc_safe_point_pending;

//
// debugger.c: the REPL UI
//

void debugger_disassemble_current(VirtualMachine *vm);
void debugger_print_stack(VirtualMachine *vm, int count);
void debugger_print_registers(VirtualMachine *vm);
void debugger_reresolve_breakpoints(VirtualMachine *vm);
Node *cc_ast_var_node(VirtualMachine *vm, Obj *var); // reflection.c

typedef struct {
    int bodies, depth;
} CcBodyMark;
// Bracket one comptime run, for the bodies it installs.
CcBodyMark cc_comptime_bodies_begin(void);
void       cc_comptime_bodies_end(VirtualMachine *vm, CcBodyMark mark, bool ok);
char *cc_repl_read_unit_stdin(const char *prompt);
const char *cc_function_source(const Obj *fn, size_t *len);
int cc_debug_fix_edit(VirtualMachine *vm, const char *name, const char *editor);

//
// host_signal.c
//

// Marks the calling thread as inside a native call. A host fault there during
// comptime ends the process at once, since libc may hold a lock.
void cccc_host_native_enter(const char *name);
void cccc_host_native_leave(void);

//
// host_backtrace.c
//

// Memo of a pure walk over an expression tree, keyed by node. Only a walk that
// did WALK_MEMO_MIN nodes of work is recorded, so a small expression never
// touches the map while a long operator chain is walked once. Active only
// inside gen_function, which clears it.
#define WALK_MEMO_MIN 64
typedef struct {
    HashMap map;
    long    work; // nodes walked so far on this thread
} WalkMemo;
extern _Thread_local WalkMemo cg_funcall_memo, cg_fold_memo;
void *walk_memo_get(WalkMemo *m, const Node *n);
void  walk_memo_put(WalkMemo *m, const Node *n, void *val, long work_since);
void  walk_memo_begin(void);
void  walk_memo_end(void);
void  walk_memo_reset(void);

// Run fn(arg) on a 256 MB lazily committed thread stack, for deep recursion.
// An error raised inside is re-raised on the caller's stack. A call made from
// that stack runs directly.
void cc_on_large_stack(VirtualMachine *vm, void (*fn)(void *), void *arg);

// Report "nesting too deep" at tok when the calling thread's stack is nearly
// used up. Called at the recursion points of the parser.
void cc_stack_check(VirtualMachine *vm, Token *tok);

/* Print a host C backtrace to stderr.  Safe to call from a signal handler
 * after cc_host_backtrace_init() has completed. */
void cc_host_backtrace_print(void);

//
// (the serializer's public entry point, cc_serialize_program, is declared
// in cccc.h; the internal split lives in serialize_internal.h)
//

//
// dump_ast.c
//

void cc_dump_node(FILE *f, Node *node,
                  int verbose);   // single-node dump (used by relfection.c)
const char *
cc_node_kind_name(NodeKind kind); // kind→string (used by relfection.c)
const char *
cc_type_kind_name(TypeKind kind); // kind→string (used by the serializer's #963c
                                  // hard-error arms)
void cc_dump_type(FILE *f,
                  Type *ty); // C-ish type spelling (used by the REPL, #661)

// Recursive aggregate/scalar value formatter (#666), shared between the REPL
// and (follow-up) the debugger's inspect/print commands. Neither prints a
// "(type) " prefix or trailing newline -- callers add that themselves, since
// the debugger will want "name = value" rather than "(type) value".
//
// cc_dump_value: memory-based -- addr points directly at a live value of
// type ty (a global/RETBUF-pool/heap address the caller already validated is
// still live). This is the entry point for the debugger follow-up: it always
// has a frame/global address and a Type, never registers.
void cc_dump_value(FILE *f, VirtualMachine *vm, Type *ty, const void *addr);
// cc_dump_value_reg: REPL glue -- ty's result came back in a register pair
// (ival/fval) rather than from a known address. For TY_STRUCT/TY_UNION/
// TY_ARRAY, ival *is* the address (RETBUF pool for a returned
// struct/union, data-segment address for an array lvalue), so this
// just validates and delegates to cc_dump_value.
void cc_dump_value_reg(FILE *f, VirtualMachine *vm, Type *ty, long long ival,
                       double fval);

//
// json.c
//

void serialize_type_json(FILE *f, Type *ty, int indent);
void print_indent(FILE *f, int indent);
void print_escaped_string(FILE *f, const char *str);

//
// url_fetch.c
//

void init_url_cache(VirtualMachine *vm);

// watch.c: the running cccc executable's absolute path.
bool cccc_self_path(char *out, size_t cap);
void clear_url_cache(VirtualMachine *vm);
char *fetch_url_to_cache(VirtualMachine *vm, const char *url);

//
// stdlib
//

// vm.c — global pointer to the currently executing VM (set/cleared by
// cc_run_at)
extern VirtualMachine *cc_running_vm;

// reflection.c — the VM live for the current compile. Seeded by cc_init,
// save/restored around macro execution windows in macros.c, cleared by
// cc_destroy. Every comptime __builtin_* reads this instead of taking an
// explicit VirtualMachine* parameter.
extern VirtualMachine *__builtin_current_vm;

// Preprocess include/cccc/testing.h and register CCCC_ASSERT* macros; see
// cc_inject_test_header's definition (src/cccc/testing.c) for the full contract.
Token *cc_inject_test_header(VirtualMachine *vm);

// safety.c: detector names and the -0..-3 levels.
// The bits of detector `name` (`-` and `_` alike) or of a group such as
// `pointers`; false for an unknown name.
bool cc_safety_name_bits(const char *name, size_t len, uint32_t *bits);
// What level 0..3 turns on, the VM heap included (0 for level 0).
uint32_t cc_safety_level_bits(int level);
// Applies a `--safety=` list ("uaf,-leaks") to *flags and adds the bits it
// names to *named (may be NULL). On an unknown name, copies it to `bad`.
bool cc_safety_apply_list(const char *list, uint32_t *flags, uint32_t *named,
                          char *bad, size_t bad_size);
// The name of the single-detector bit `bit`, or NULL.
const char *cc_safety_bit_name(uint32_t bit);
void cc_safety_seed_canary(VirtualMachine *vm);
// Stack-side handlers (src/core/safety_stack.c).
int  cc_safety_chkp3_dangling(VirtualMachine *vm, long long ptr);
void cc_safety_frames_unwind(VirtualMachine *vm, long long *new_bp);
int  cc_safety_exec(VirtualMachine *vm, int op);
// Heap-side handlers (src/core/safety_heap.c).
int  cc_safety_exec_heap(VirtualMachine *vm, int op);
int  cc_safety_chkp3_heap(VirtualMachine *vm, long long ptr);
void cc_safety_release(VirtualMachine *vm, const HeapBlockInfo *info);
void cc_safety_release_frame(VirtualMachine *vm, void *p);
void cc_safety_heap_destroy(VirtualMachine *vm);
void cc_safety_clear_host_args(VirtualMachine *vm, const long long *args, int n);
void cc_safety_shadow_copy(VirtualMachine *vm, void *dst, const void *src,
                           size_t len);

// preprocess.c — parse a whitespace-separated CLI-flag string (as allowed in
// Parses a whitespace-separated CLI-flag string from
// [[cccc::test(flags="...")]] into a CcTestFlagsDelta.  Supports safety
// presets, -O levels, safety check flags, -W*/-Werror* warning flags, and
// -f/-fno- optimisation-pass flags. Unknown or malformed flags are reported via
// error_tok() at src_tok's source location and terminate compilation.
void cc_parse_test_flags(VirtualMachine *vm, Token *src_tok,
                         const char *flags_str, const char *test_name,
                         CcTestFlagsDelta *out);

// exec.c: shared infrastructure for spawning host toolchain processes
// (cc/ar/ld), used by both a native build (main.c) and cccc build (build.c).
typedef struct {
    const char **data;
    int          len;
    int          cap;
} ArgVec;

void argv_push(ArgVec *args, const char *arg);
int run_argv(char *const argv[]);
int run_argv_env(char *const argv[], char *const envp[]);
// Optional fork and post-reap replacements for run_argv_env()'s child, set by
// the build driver so its signal forwarder knows the compiler child.
extern pid_t (*cc_run_fork)(void);
extern void (*cc_run_reap)(pid_t);
int run_argv_quiet(char *const argv[]);

// Host `-std=` ladder (#1053/#1073/#1187/#1218/#1273/#1274): shared by
// a native build (src/cccc/main.c) and cccc build native targets (src/cccc/build.c). See the
// rationale comment above build_std_candidates() in src/core/exec.c.
enum {
    CCCC_STD_PROBE_EXPLICIT   = 1 << 0, // user named --std=: never descend
    CCCC_STD_PROBE_PREFER_GNU = 1 << 1, // try gnu<NN> before c<NN> (#1187)
    CCCC_STD_PROBE_C11_FLOOR  = 1 << 2, // never resolve below C11 (#1273)
};
// First -std=<spelling> `cc` accepts for this (vm, flags) request, or NULL
// if none are. Memoized per (cc, flags).
const char *cccc_resolve_host_std(VirtualMachine *vm, const char *cc,
                                  int flags);
// Every spelling that request would try, as a human-readable comma list --
// for a "host compiler accepts none of these" diagnostic.
void cccc_host_std_spellings(VirtualMachine *vm, int flags, char *buf,
                             size_t n);
// Does `cc`, with no -std= forwarded at all, accept the C11 constructs the
// a native build serializer emits unconditionally? Memoized per cc.
bool cccc_host_default_has_c11(const char *cc);

// Preprocess include/cccc/building.h; see cc_inject_build_header's
// definition (src/cccc/build.c) for the full contract.
Token *cc_inject_build_header(VirtualMachine *vm);

//
// build.c (cccc build mode)
//
char *cccc_find_native_tool(const char *tool);
char *cccc_path_find_executable(
    const char *name); // silent PATH probe (no error print)

void register_ctype_functions(VirtualMachine *vm);
void register_fenv_functions(VirtualMachine *vm);
void register_locale_functions(VirtualMachine *vm);
// exit() after the guest's atexit handlers and destructors have run.
void cccc_guest_exit(int status);
void register_math_functions(VirtualMachine *vm);
void register_fpclass_functions(VirtualMachine *vm);
bool cc_is_fpclass_function(const char *name);
void register_complex_functions(VirtualMachine *vm);
void register_errno_functions(VirtualMachine *vm);
void register_threads_functions(VirtualMachine *vm);
void cccc_pthread_cleanup(VirtualMachine *vm);
bool cccc_pthread_should_abandon(VirtualMachine *vm);
void cccc_pthread_main_unwinding(VirtualMachine *vm);
void cccc_pthread_main_park(VirtualMachine *vm);
void cccc_pthread_main_reclaim(VirtualMachine *vm);
bool cccc_pthread_any_live(VirtualMachine *vm);
// Ends the threads a comptime run at `level` started (at that depth or
// deeper), as returning from main ends a program's: each quits when it next
// takes the GIL, without touching the VM. Call with the GIL held.
void cccc_pthread_end_comptime(VirtualMachine *vm, int level);
int  cccc_pthread_reap_abandoned(VirtualMachine *vm, unsigned epoch,
                                 int grace_ms);
void register_signal_functions(VirtualMachine *vm);

/* VM-managed signal pending flags (set only by async-safe native shims) */
extern volatile sig_atomic_t _cccc_pending[CCCC_NSIG];
extern volatile sig_atomic_t _cccc_any_pending;

/* --watch: cc_watch_notify() requests a safe point (cc_request_safe_point)
   from the watcher's thread; the dispatch loop then runs cc_watch_apply()
   (src/cccc/reload.c) through the safe_point hook. */
void cc_request_safe_point(void);
void cc_watch_notify(void);
void cc_watch_apply(VirtualMachine *vm);

// Include graph (src/core/preprocess.c): cc_preprocess records the files each
// root reads in vm->compiler.tu_deps. A re-preprocess of the same root keeps
// the set it replaced until it is committed or rolled back.
HashMap *cc_deps_begin(VirtualMachine *vm, const char *root);
void cc_deps_install(VirtualMachine *vm, const char *root, HashMap *outer);
void cc_deps_commit(VirtualMachine *vm);
void cc_deps_rollback(VirtualMachine *vm, const char *root);
void cc_deps_abort(VirtualMachine *vm, HashMap *outer);
void cc_deps_free_all(VirtualMachine *vm);

/* Comparison helpers for test attribute assertions (CmpOp). */
static inline const char *cmp_op_str(CmpOp op) {
    switch (op) {
        case CMP_EQ:
            return "=";
        case CMP_NE:
            return "!=";
        case CMP_LT:
            return "<";
        case CMP_LE:
            return "<=";
        case CMP_GT:
            return ">";
        case CMP_GE:
            return ">=";
        default:
            return "?";
    }
}

static inline bool apply_cmp_op_i64(CmpOp op, int64_t a, int64_t b) {
    switch (op) {
        case CMP_EQ:
            return a == b;
        case CMP_NE:
            return a != b;
        case CMP_LT:
            return a < b;
        case CMP_LE:
            return a <= b;
        case CMP_GT:
            return a > b;
        case CMP_GE:
            return a >= b;
        default:
            return false;
    }
}

static inline bool apply_cmp_op_f64(CmpOp op, double a, double b, double eps) {
    switch (op) {
        case CMP_EQ: {
            double d = a - b;
            return d < eps && d > -eps;
        }
        case CMP_NE: {
            double d = a - b;
            return !(d < eps && d > -eps);
        }
        case CMP_LT:
            return a < b;
        case CMP_LE:
            return a <= b;
        case CMP_GT:
            return a > b;
        case CMP_GE:
            return a >= b;
        default:
            return false;
    }
}

/* Async-safe native shim installed for user-registered VM signal handlers */
void _cccc_sig_shim(int sig);
/* Async-safe SA_SIGINFO variant (#745) -- also captures siginfo_t fields for
   cccc_guest_siginfo_for to materialize as a guest-layout siginfo_t later,
   from the dispatch loop rather than from native signal context. */
void _cccc_sig_shim_info(int sig, siginfo_t *info, void *ucontext);
/* Returns (as a guest-visible address) a host-static, guest-layout
   siginfo_t for signal sig, populated either from real captured async data
   (synthesized == 0) or synthesized per raise()'s own POSIX semantics
   (synthesized == 1: si_code = SI_USER, si_pid/si_uid = getpid()/getuid()).
   See src/stdlib/signal.c. */
long long cccc_guest_siginfo_for(int sig, int synthesized);
/* #787: called by both signal-delivery sites (vm.c's dispatch-loop poll and
   op_VRAISE_fn in ops.c) immediately after pushing the handler's return
   address onto the VM stack and before jumping to it. Pushes a SigFrame so
   the dispatch loop can detect the handler's return and restore
   vm->sig_blocked, applies sa_mask/SA_NODEFER to vm->sig_blocked for the
   duration of the handler, and -- if the slot requests SA_RESETHAND --
   resets the disposition to SIG_DFL before returning. Returns the sa_flags
   value as it stood at the moment of delivery (the caller's SA_SIGINFO
   check must use this return value, not slot->sa_flags, since SA_RESETHAND
   may have just zeroed the live slot). `async` must be true from the
   dispatch loop's pending-signal poll (asynchronous, can land mid-
   instruction -- takes a register-file snapshot, #877) and false from
   op_VRAISE_fn (synchronous, runs at a call boundary -- no snapshot
   needed). See src/stdlib/signal.c. */
int cccc_signal_prepare_delivery(VirtualMachine *vm, int sig, SigSlot *slot,
                                 bool async);
/* #787: called from the dispatch loop, gated on vm->sig_depth != 0. Pops
   any SigFrame(s) whose handler has returned (vm->sp risen back above
   f->sp_at_entry) and restores vm->sig_blocked, so a signal deferred while
   blocked can be redelivered. #877: also restores the register-file
   snapshot taken at async delivery, but only on a genuine handler return
   (not a longjmp() out of the handler). See src/stdlib/signal.c. */
void cccc_signal_poll_handler_returns(VirtualMachine *vm);
void register_stdio_functions(VirtualMachine *vm);
void register_stdlib_functions(VirtualMachine *vm);
void register_string_functions(VirtualMachine *vm);

void register_time_functions(VirtualMachine *vm);
void register_wide_functions(VirtualMachine *vm);
void register_wide_bitint_functions(VirtualMachine *vm);

// Comptime reflection builtins: CC_BUILTIN(fn, nargs) goes directly above the
// definition (prototype comes from include/cccc/reflection.h, or driver.h for
// the driver API) and registers it
// as an FFI function. nargs counts fixed arguments for _VARIADIC.
typedef struct CcBuiltin CcBuiltin;
typedef enum {
    CC_RET_HANDLE = 0, // integer or opaque compiler handle
    CC_RET_CSTR,       // host C string; comptime gets a VM-heap copy
    CC_RET_NODES,      // host Node * array of macro_vararg_count elements
} CcBuiltinRet;
// Kinds of the opaque compiler handles a builtin takes or returns. CC_H_ARRAY
// marks an array of handles (`Node **nodes, int count`); with CC_H_STR it is an
// array of C strings (`const char **names, int n`).
typedef enum {
    CC_H_NONE = 0,
    CC_H_NODE,
    CC_H_TYPE,
    CC_H_MEMBER,
    CC_H_OBJ,
    CC_H_TOKEN,
    CC_H_ENUM_CONSTANT,
    CC_H_ATTR_TARGET,
    CC_H_TOK_CURSOR,
    CC_H_READER,
    CC_H_STR,
    CC_H_UNIT,
    CC_H_PROGRAM,
    CC_H_KIND_MASK = 0x0f,
    CC_H_ARRAY     = 0x10,
} CcHandleKind;

#define CC_BUILTIN_MAX_PARAMS 24
#define CC_BUILTIN_SPEC_MAX   (CC_BUILTIN_MAX_PARAMS * 6 + 1)

struct CcBuiltin {
    const char  *name;
    void        *fn;
    int          nargs;
    bool         variadic;
    int          returns_double; // 0 = integer/pointer, 1 = double, 2 = float
    CcBuiltinRet ret;
    CcBuiltin   *next;
    // Handle and pointer signature read from the reflection.h prototype at the
    // first call site (cccc_builtin_note_signature). arg_spec uses the libc
    // spec grammar of src/cccc/comptime_args.c.
    bool    sig_ready;
    char    arg_spec[CC_BUILTIN_SPEC_MAX];
    uint8_t ret_kind;
    uint8_t arg_kind[CC_BUILTIN_MAX_PARAMS];
    int8_t  arg_count[CC_BUILTIN_MAX_PARAMS]; // count arg of an array
};
extern CcBuiltin *cc_builtins;

// A host string or Node array a builtin returned, copied into the VM heap.
void *cc_builtin_result_to_vm(VirtualMachine *vm, CcBuiltinRet ret, void *host);

// Highest splice index a Quote template references.
int cc_quote_max_index(const char *tmpl);

#define CC_BUILTIN_RET(fn, nargs, variadic, returns_double, ret)               \
    static CcBuiltin cc_builtin_##fn = {                                       \
        #fn, (void *)fn, nargs, variadic, returns_double, ret, NULL};          \
    __attribute__((constructor)) static void cc_builtin_register_##fn(void) {  \
        cc_builtin_##fn.next = cc_builtins;                                    \
        cc_builtins          = &cc_builtin_##fn;                               \
    }                                                                          \
    extern CcBuiltin *cc_builtins
#define CC_BUILTIN_EX(fn, nargs, variadic, returns_double)                     \
    CC_BUILTIN_RET(fn, nargs, variadic, returns_double, CC_RET_HANDLE)
#define CC_BUILTIN(fn, nargs)          CC_BUILTIN_EX(fn, nargs, false, 0)
#define CC_BUILTIN_CSTR(fn, nargs)                                             \
    CC_BUILTIN_RET(fn, nargs, false, 0, CC_RET_CSTR)
#define CC_BUILTIN_NODES(fn, nargs)                                            \
    CC_BUILTIN_RET(fn, nargs, false, 0, CC_RET_NODES)
#define CC_BUILTIN_VARIADIC(fn, nargs) CC_BUILTIN_EX(fn, nargs, true, 0)
#define CC_BUILTIN_DOUBLE(fn, nargs)   CC_BUILTIN_EX(fn, nargs, false, 1)
