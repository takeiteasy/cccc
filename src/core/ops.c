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
*/

/*
 * Instruction encoding:
 *   RRR format: [OPCODE] [rd:8|rs1:8|rs2:8|unused:40]
 *   RI format:  [OPCODE] [rd:8|unused:56] [immediate:64]
 */

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "debug.h"
#include "host.h"
#include "race.h"
#include "safety.h"

// ========== Arithmetic Operations ==========

static inline int op_ADD3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long a = vm->regs[rs1];
    long long b = vm->regs[rs2];

    if (rd != REG_ZERO)
        vm->regs[rd] =
            (long long)((unsigned long long)a + (unsigned long long)b);
    return 0;
}

static inline int op_SUB3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long a = vm->regs[rs1];
    long long b = vm->regs[rs2];

    if (rd != REG_ZERO)
        vm->regs[rd] =
            (long long)((unsigned long long)a - (unsigned long long)b);
    return 0;
}

static inline int op_MUL3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long a = vm->regs[rs1];
    long long b = vm->regs[rs2];

    if (rd != REG_ZERO)
        vm->regs[rd] =
            (long long)((unsigned long long)a * (unsigned long long)b);
    return 0;
}

static inline int op_DIV3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long a = vm->regs[rs1];
    long long b = vm->regs[rs2];

    // Check for division by zero
    if (b == 0) {
        printf("\n========== DIVISION BY ZERO ==========\n");
        printf("Attempted division by zero\n");
        printf("Operands: %lld / 0\n", a);
        printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("======================================\n");
        return -1;
    }

    if (rd != REG_ZERO)
        vm->regs[rd] = (a == LLONG_MIN && b == -1) ? LLONG_MIN : a / b;
    return 0;
}

// Signed range of a `width`-bit operation (width 64 is the full register).
static inline bool fits_signed_width(long long v, int width) {
    if (width <= 0 || width >= 64)
        return true;
    int shift = 64 - width;
    return (long long)((unsigned long long)v << shift) >> shift == v;
}

static int report_checked_overflow(VirtualMachine *vm, const char *what,
                                   long long a, char op, long long b,
                                   int width) {
    printf("\n========== INTEGER OVERFLOW ==========\n");
    printf("%s overflow detected\n", what);
    printf("Operands: %lld %c %lld (%d-bit)\n", a, op, b, width);
    printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
           (long long)vm->pc);
    printf("======================================\n");
    return -1;
}

// ADDC/SUBC/MULC/DIVC: [rd:8|rs1:8|rs2:8|width:8], width = signed bits of the
// operation's type; the result must fit it.
#define CHECKED_ARITH_OP(NAME, WHAT, SYM, BUILTIN)                             \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs1, rs2, width;                                         \
        DECODE_RRRS(operands, rd, rs1, rs2, width);                            \
        long long a = vm->regs[rs1];                                           \
        long long b = vm->regs[rs2];                                           \
        long long result;                                                      \
        if (BUILTIN(a, b, &result) || !fits_signed_width(result, width))       \
            return report_checked_overflow(vm, WHAT, a, SYM, b, width);        \
        if (rd != REG_ZERO)                                                    \
            vm->regs[rd] = result;                                             \
        return 0;                                                              \
    }

CHECKED_ARITH_OP(ADDC, "Addition", '+', __builtin_add_overflow)
CHECKED_ARITH_OP(SUBC, "Subtraction", '-', __builtin_sub_overflow)
CHECKED_ARITH_OP(MULC, "Multiplication", '*', __builtin_mul_overflow)

static inline int op_DIVC_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2, width;
    DECODE_RRRS(operands, rd, rs1, rs2, width);
    long long a = vm->regs[rs1];
    long long b = vm->regs[rs2];

    if (b == 0) {
        printf("\n========== DIVISION BY ZERO ==========\n");
        printf("Attempted division by zero\n");
        printf("Operands: %lld / 0\n", a);
        printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("======================================\n");
        return -1;
    }

    // MIN / -1 does not fit: LLONG_MIN at 64 bits, -(2^(width-1)) narrower.
    if (b == -1 &&
        (a == LLONG_MIN || (width < 64 && !fits_signed_width(-a, width))))
        return report_checked_overflow(vm, "Division", a, '/', b, width);

    if (rd != REG_ZERO)
        vm->regs[rd] = a / b;
    return 0;
}

static inline int op_MOD3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long a = vm->regs[rs1];
    long long b = vm->regs[rs2];

    // Check for modulo by zero
    if (b == 0) {
        printf("\n========== MODULO BY ZERO ==========\n");
        printf("Attempted modulo by zero\n");
        printf("Operands: %lld %% 0\n", a);
        printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("======================================\n");
        return -1;
    }

    if (rd != REG_ZERO)
        vm->regs[rd] = b == -1 ? 0 : a % b;
    return 0;
}

// ========== Bitwise Operations ==========

static inline int op_AND3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = vm->regs[rs1] & vm->regs[rs2];
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_OR3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = vm->regs[rs1] | vm->regs[rs2];
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_XOR3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = vm->regs[rs1] ^ vm->regs[rs2];
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SHL3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    // Shift in unsigned space: left-shifting a negative value, or shifting a
    // 1-bit into/past the sign bit, is UB on signed long long. The unsigned
    // result is bit-identical on all two's-complement targets. The count is
    // masked because a host shift by 64 or more, or a negative one, is UB.
    long long result =
        (long long)((unsigned long long)vm->regs[rs1] << (vm->regs[rs2] & 63));
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SHR3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = vm->regs[rs1] >> (vm->regs[rs2] & 63);
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_UDIV3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    unsigned long long a = (unsigned long long)vm->regs[rs1];
    unsigned long long b = (unsigned long long)vm->regs[rs2];

    if (b == 0) {
        printf("\n========== DIVISION BY ZERO ==========\n");
        printf("Attempted unsigned division by zero\n");
        printf("Operands: %llu / 0\n", a);
        printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("======================================\n");
        return -1;
    }

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)(a / b);
    return 0;
}

static inline int op_UMOD3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    unsigned long long a = (unsigned long long)vm->regs[rs1];
    unsigned long long b = (unsigned long long)vm->regs[rs2];

    if (b == 0) {
        printf("\n========== MODULO BY ZERO ==========\n");
        printf("Attempted unsigned modulo by zero\n");
        printf("Operands: %llu %% 0\n", a);
        printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("======================================\n");
        return -1;
    }

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)(a % b);
    return 0;
}

static inline int op_USHR3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    unsigned long long result =
        (unsigned long long)vm->regs[rs1] >> (vm->regs[rs2] & 63);
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)result;
    return 0;
}

// ========== Comparison Operations ==========

static inline int op_SEQ3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = (vm->regs[rs1] == vm->regs[rs2]) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SNE3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = (vm->regs[rs1] != vm->regs[rs2]) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SLT3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = (vm->regs[rs1] < vm->regs[rs2]) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SGE3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = (vm->regs[rs1] >= vm->regs[rs2]) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SGT3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = (vm->regs[rs1] > vm->regs[rs2]) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_SLE3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    long long result = (vm->regs[rs1] <= vm->regs[rs2]) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_ULT3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    unsigned long long a      = (unsigned long long)vm->regs[rs1];
    unsigned long long b      = (unsigned long long)vm->regs[rs2];
    long long          result = (a < b) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_ULE3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    unsigned long long a      = (unsigned long long)vm->regs[rs1];
    unsigned long long b      = (unsigned long long)vm->regs[rs2];
    long long          result = (a <= b) ? 1 : 0;
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

// ========== Data Movement ==========

static inline int op_LI3_fn(VirtualMachine *vm) {
    // Load immediate: [LI3] [rd:8] [immediate:64]
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long imm = cc_read_i64(vm);
    if (rd != REG_ZERO)
        vm->regs[rd] = imm;
    return 0;
}

// -fthread-safety (race.h).
static inline void race_access(VirtualMachine *vm, const void *addr,
                               size_t size, int kind) {
    if (__builtin_expect(vm->race_on, 0))
        cc_race_access(vm, addr, size, kind);
}

// ---------------------------------------------------------------------------
// Comptime memory containment
// ---------------------------------------------------------------------------
// While comptime code runs (comptime_depth > 0) a guest load or store must
// land inside VM memory, so a forged address becomes a compile error instead
// of a host fault. Applies to the register-addressed memory ops: LDR/STR,
// FLDR/FSTR, ALDR/ASTR/AXCHG/ACAS, MCPY, MSET. bp-relative
// LDR_LOCAL/STR_LOCAL use compiler-chosen frame offsets and are not checked;
// LEV3/CALLT instead verify the saved bp and return address (comptime_frame_*).
// MFRE/REALC (heap pointers), SETJMP/LONGJMP, the wide-bitint and
// overflow ops are checked too; libc pointer arguments are checked at the
// native-call boundary (comptime_args.c).
static bool comptime_addr_in(const void *p, size_t n, const void *base,
                             size_t len) {
    uintptr_t a = (uintptr_t)p, b = (uintptr_t)base;
    return a >= b && n <= len && a - b <= len - n;
}

// Bytes from `p` to the end of the VM segment holding it, or 0 when `p` is
// outside VM memory. Text is readable only.
static size_t comptime_vm_region_left(VirtualMachine *vm, const void *p,
                                      bool write) {
    const struct {
        const void *base;
        size_t      len;
        bool        readonly;
    } regions[] = {
        {vm->data_seg, vm->data_committed, false},
        {vm->data_seg + vm->poolsize_max -
             (size_t)vm->unsized_slots * CCCC_UNSIZED_SLOT,
         (size_t)vm->unsized_slots * CCCC_UNSIZED_SLOT, false},
        {vm->heap_seg, vm->heap_committed, false},
        {vm->stack_base, vm->stack_committed, false},
        {vm->current_tls_seg, vm->current_tls_size, false},
        {vm->text_seg, vm->text_committed, true},
    };
    for (size_t i = 0; i < sizeof(regions) / sizeof(regions[0]); i++) {
        if (regions[i].readonly && write)
            continue;
        if (comptime_addr_in(p, 1, regions[i].base, regions[i].len))
            return regions[i].len -
                   (size_t)((uintptr_t)p - (uintptr_t)regions[i].base);
    }
    return 0;
}

// VM segments, then the host data objects comptime may read.
static size_t comptime_region_left(VirtualMachine *vm, const void *p,
                                   bool write) {
    size_t left = comptime_vm_region_left(vm, p, write);
    if (left || !vm->comptime_hooks)
        return left;
    return vm->comptime_hooks->host_range_left(p, write);
}

bool cccc_comptime_in_vm(VirtualMachine *vm, const void *p) {
    return comptime_vm_region_left(vm, p, false) != 0;
}

bool cccc_comptime_addr_ok(VirtualMachine *vm, const void *p, size_t n,
                           bool write) {
    if (n == 0)
        return true;
    return comptime_region_left(vm, p, write) >= n;
}

static bool in_vm_heap(VirtualMachine *vm, const void *p) {
    return (const char *)p >= vm->heap_seg && (const char *)p < vm->heap_end;
}

size_t cccc_comptime_arg_left(VirtualMachine *vm, const void *p, bool write) {
    if (!in_vm_heap(vm, p))
        return comptime_region_left(vm, p, write);
    HeapBlockInfo b;
    if (!heap_alloc_find(vm->heap_alloc, p, &b) || b.freed)
        return 0;
    size_t off = (size_t)((const char *)p - b.base);
    return off < b.requested ? b.requested - off : 0;
}

bool cccc_comptime_arg_ok(VirtualMachine *vm, const void *p, size_t n,
                          bool write) {
    return n == 0 || cccc_comptime_arg_left(vm, p, write) >= n;
}

long long cccc_comptime_cstr_len(VirtualMachine *vm, const void *p,
                                 size_t limit) {
    size_t left = cccc_comptime_arg_left(vm, p, false);
    if (left > limit)
        left = limit;
    const char *nul = left ? memchr(p, 0, left) : NULL;
    return nul ? (long long)(nul - (const char *)p) : -1;
}

int cccc_comptime_fault(VirtualMachine *vm, const char *what, const void *p,
                        size_t n, bool write) {
    printf("\n========== COMPTIME MEMORY ACCESS ==========\n");
    if (what)
        printf("%s: ", what);
    printf("%s of %zu byte(s) at %p ", write ? "Write" : "Read", n, p);
    HeapBlockInfo b;
    // In VM memory, so it is the heap block that refused it.
    if (!in_vm_heap(vm, p) || comptime_vm_region_left(vm, p, write) < n)
        printf("is outside VM memory\n");
    else if (!heap_alloc_find(vm->heap_alloc, p, &b) || b.freed ||
             (size_t)((const char *)p - b.base) > b.requested)
        printf("is not in a live heap block\n");
    else if (n <= b.requested - (size_t)((const char *)p - b.base))
        printf("starts a string with no NUL in its %zu-byte heap block\n",
               b.requested);
    else
        printf("runs past a %zu-byte heap block\n", b.requested);
    printf("PC: 0x%llx\n", (long long)vm->pc);
    printf("============================================\n");
    return -1;
}

int cccc_comptime_abort(VirtualMachine *vm, const char *msg) {
    printf("\n========== COMPTIME MEMORY ACCESS ==========\n");
    printf("%s\n", msg);
    printf("PC: 0x%llx\n", (long long)vm->pc);
    printf("============================================\n");
    return -1;
}

static __attribute__((noinline)) int comptime_contain_fault(VirtualMachine *vm,
                                                            const void     *p,
                                                            size_t          n,
                                                            bool write) {
    return cccc_comptime_fault(vm, NULL, p, n, write);
}

// A copy or fill of a whole object is held to its heap block too.
#define COMPTIME_CONTAIN_BLOCK(vm, p, n, write)                                \
    do {                                                                       \
        if (__builtin_expect((vm)->comptime_depth != 0, 0) &&                  \
            !cccc_comptime_arg_ok((vm), (const void *)(p), (n), (write)))      \
            return comptime_contain_fault((vm), (const void *)(p), (n),        \
                                          (write));                            \
    } while (0)

#define COMPTIME_CONTAIN(vm, p, n, write)                                      \
    do {                                                                       \
        if (__builtin_expect((vm)->comptime_depth != 0, 0) &&                  \
            !cccc_comptime_addr_ok((vm), (const void *)(p), (n), (write)))     \
            return comptime_contain_fault((vm), (const void *)(p), (n),        \
                                          (write));                            \
    } while (0)

static inline int op_LDA3_fn(VirtualMachine *vm) {
    // Load data-relative address: [LDA3] [rd:8] [byte_offset:64]
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)(vm->data_seg + offset);
    return 0;
}

static inline int op_LDTLS3_fn(VirtualMachine *vm) {
    // Load TLS-relative address: [LDTLS3] [rd:8] [byte_offset:64]
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)(vm->current_tls_seg + offset);
    return 0;
}

static inline int op_LTA3_fn(VirtualMachine *vm) {
    // Load text-relative address: [LTA3] [rd:8] [byte_offset:64]
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    if (rd != REG_ZERO)
        vm->regs[rd] = offset;
    return 0;
}

static inline int op_MOV3_fn(VirtualMachine *vm) {
    // Move register: [MOV3] [rd:8|rs1:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    (void)rs2; // Unused
    if (rd != REG_ZERO)
        vm->regs[rd] = vm->regs[rs1];
    return 0;
}

// ========== Register-Based Calling Convention ==========

// ---- heap-reclamation mark stack ----
//
// Each mark is the length of the thread's FrameAllocs (its live alloca and VLA
// blocks) when it was pushed: push at ENT3, drop at LEV3/CALLT, truncate at
// LONGJMP, with a per-block entry (HMRK/HREL) alongside the per-frame one --
// see HeapMarks' own comment (vm_runtime.h) for why. Releasing a mark frees the
// blocks above it. Defined here so ENT3/LEV3/CALLT below can call them; the
// release itself needs the allocator calls that sit later in this file.
typedef enum {
    HEAP_SWEEP_VLA_ONLY,         // HREL: ALLOC_KIND_FRAME only (a VLA's own
                                 // storage dies at its declaring block's exit;
                                 // a bare alloca in the same block must not be
                                 // swept here, it lives until the frame exits)
    HEAP_SWEEP_FRAME_AND_ALLOCA, // LEV3/LONGJMP: both ALLOC_KIND_FRAME and
                                 // ALLOC_KIND_ALLOCA -- nothing automatic
                                 // is left un-reclaimed at frame exit
} HeapSweepSet;

static void frame_allocs_release(VirtualMachine *vm, int mark,
                                 HeapSweepSet sweep);

// Push a new mark for `bp` at `depth` (-1 == a frame's own ENT3 entry, >= 0
// == a block's HMRK). First truncates any existing entry for this exact
// (bp, depth-or-deeper) pair: a loop iteration or backward goto re-entering
// the same block must not accumulate stale siblings from a previous pass,
// and a bp reused by a later, unrelated call (after a LEV3/CALLT pop that
// itself was skipped by this function's own realloc-OOM fallback below)
// must not be confused with the current one.
static void heap_marks_push(VirtualMachine *vm, long long *bp, int depth) {
    while (vm->heap_marks.count > 0 &&
           vm->heap_marks.bps[vm->heap_marks.count - 1] == bp &&
           vm->heap_marks.depths[vm->heap_marks.count - 1] >= depth)
        vm->heap_marks.count--;

    if (vm->heap_marks.count == vm->heap_marks.capacity) {
        int new_cap =
            vm->heap_marks.capacity ? vm->heap_marks.capacity * 2 : 64;
        long long **new_bps =
            realloc(vm->heap_marks.bps, (size_t)new_cap * sizeof(long long *));
        if (new_bps)
            vm->heap_marks.bps = new_bps;
        int *new_depths =
            realloc(vm->heap_marks.depths, (size_t)new_cap * sizeof(int));
        if (new_depths)
            vm->heap_marks.depths = new_depths;
        int *new_marks =
            realloc(vm->heap_marks.marks, (size_t)new_cap * sizeof(int));
        if (new_marks)
            vm->heap_marks.marks = new_marks;
        if (!new_bps || !new_depths || !new_marks) {
            // Internal bookkeeping OOM: skip tracking this mark. Its range
            // simply won't be reclaimed -- no false reclamation, only a
            // missed opportunity, mirroring frame_epoch_push's identical
            // fallback above.
            return;
        }
        vm->heap_marks.capacity = new_cap;
    }
    vm->heap_marks.bps[vm->heap_marks.count]    = bp;
    vm->heap_marks.depths[vm->heap_marks.count] = depth;
    vm->heap_marks.marks[vm->heap_marks.count]  = vm->frame_allocs.count;
    vm->heap_marks.count++;
}

// Pops every heap_marks entry belonging to `vm->bp` -- both the frame's own
// ENT3 entry (depth == -1) and any surviving block-level HMRK entries
// (depth >= 0, left behind by a break/continue/goto/return that skipped
// its block's own HREL) -- and reports the SMALLEST (earliest-pushed)
// mark among them via *out_mark. Entries for one bp are pushed in
// non-decreasing mark order (a live frame's list only grows between
// pushes), so the entry popped LAST here -- the earliest-pushed one --
// holds the smallest mark, with no need to specifically hunt for the
// depth == -1 entry (which may be absent if its own push was skipped by
// heap_marks_push's OOM fallback above).
// Returns false (leaving *out_mark untouched) if no entry matched.
static bool heap_marks_pop_frame(VirtualMachine *vm, int *out_mark) {
    bool any = false;
    while (vm->heap_marks.count > 0 &&
           vm->heap_marks.bps[vm->heap_marks.count - 1] == vm->bp) {
        vm->heap_marks.count--;
        *out_mark = vm->heap_marks.marks[vm->heap_marks.count];
        any       = true;
    }
    return any;
}

// Drop `vm->bp`'s entries at `depth` or deeper and release from the oldest of
// their marks: no VLA that deep is in scope any more.
static void heap_marks_release(VirtualMachine *vm, int depth) {
    int mark = -1;
    while (vm->heap_marks.count > 0 &&
           vm->heap_marks.bps[vm->heap_marks.count - 1] == vm->bp &&
           vm->heap_marks.depths[vm->heap_marks.count - 1] >= depth)
        mark = vm->heap_marks.marks[--vm->heap_marks.count];
    if (mark >= 0)
        frame_allocs_release(vm, mark, HEAP_SWEEP_VLA_ONLY);
}

// Pop every heap_marks entry with bp < new_bp (i.e. belonging to a frame
// deeper than longjmp's target frame -- mirrors frame_epoch_truncate_to's
// exact monotonic-bps argument above) and release from the SMALLEST mark
// among them, sweeping both VLA and bare-alloca storage since those
// frames are being discarded wholesale, not merely exiting one block. The
// target frame's own entries (bp == new_bp), including any block-level
// ones for blocks longjmp jumped out of mid-scope, are deliberately left
// untouched -- same conservative "only forfeit, never over-reclaim"
// reasoning as everywhere else in this design; they will be cleaned up by
// a future HMRK re-push at an equal-or-shallower depth, or by this frame's
// own eventual LEV3.
static void heap_marks_truncate_to(VirtualMachine *vm, long long *new_bp) {
    int  mark = 0;
    bool any  = false;
    while (vm->heap_marks.count > 0 &&
           vm->heap_marks.bps[vm->heap_marks.count - 1] < new_bp) {
        vm->heap_marks.count--;
        mark = vm->heap_marks.marks[vm->heap_marks.count];
        any  = true;
    }
    if (any)
        frame_allocs_release(vm, mark, HEAP_SWEEP_FRAME_AND_ALLOCA);
}

// ---- debugger frame control (restart / return) ----

// Snapshot the frame ENT3 is creating. Records whose frames have died (bp at or
// below the new one: the stack grows down) are dropped here, so LEV3, CALLT and
// longjmp need no hook of their own.
static void frame_record_push(VirtualMachine *vm) {
    FrameRecords *fr = &vm->dbg.frame_records;
    while (fr->len > 0 && fr->v[fr->len - 1].bp <= vm->bp)
        fr->len--;
    if (fr->len == fr->cap) {
        int          cap = fr->cap ? fr->cap * 2 : 64;
        FrameRecord *p   = realloc(fr->v, (size_t)cap * sizeof(*p));
        if (!p)
            return; // restart of this frame reports "no record"
        fr->v   = p;
        fr->cap = cap;
    }
    FrameRecord *r = &fr->v[fr->len++];
    r->bp          = vm->bp;
    memcpy(r->regs, &vm->regs[REG_A0], sizeof(r->regs));
    memcpy(r->fregs, &vm->fregs[FREG_A0], sizeof(r->fregs));
}

// Retire every per-frame record of frames below `new_bp`: heap watermarks (what
// longjmp does when it discards frames).
static void vm_unwind_frames(VirtualMachine *vm, long long *new_bp) {
    cc_safety_frames_unwind(vm, new_bp);
    heap_marks_truncate_to(vm, new_bp);
}

FrameRecord *cc_find_frame_record(VirtualMachine *vm, long long *bp) {
    FrameRecords *fr = &vm->dbg.frame_records;
    for (int i = fr->len - 1; i >= 0; i--)
        if (fr->v[i].bp == bp)
            return &fr->v[i];
    return NULL;
}

// Applies the frame operation the debugger scheduled. Runs at the top of
// dispatch, never inside an instruction, so a handler that writes registers
// after the REPL returns (VRAISE, watchpoint loads) cannot clobber the result.
// The target is NULL when the function is paused at its entry, before ENT3.
void cc_apply_frame_op(VirtualMachine *vm) {
    DebuggerState *d = &vm->dbg;
    FrameOp    op = d->pending_op;
    long long *t  = d->pending_bp;
    d->pending_op = CC_FRAME_OP_NONE;

    if (op == CC_FRAME_OP_RESTART) {
        FrameRecord *r = t ? cc_find_frame_record(vm, t) : NULL;
        if (t && !r)
            return;
        if (t) {
            vm->bp = (long long *)t[0];
            vm->sp = t + 1;
            vm_unwind_frames(vm, t + 1);
            memcpy(&vm->regs[REG_A0], r->regs, sizeof(r->regs));
            memcpy(&vm->fregs[FREG_A0], r->fregs, sizeof(r->fregs));
        }
        vm->pc = d->pending_entry;
    } else if (op == CC_FRAME_OP_RETURN) {
        long long ret = t ? t[1] : *vm->sp;
        if (t) {
            vm->bp = (long long *)t[0];
            vm->sp = t + 2;
            vm_unwind_frames(vm, vm->bp);
        } else {
            vm->sp++;
        }
        if (d->pending_has_value) {
            vm->regs[REG_A0]       = d->pending_a0;
            vm->fregs[FREG_A0].f64 = d->pending_fa0;
        }
        vm->pc = ret == 0 ? CCCC_INVALID_PC : (Pc)ret;
    } else {
        return;
    }
}

// Comptime frame records: ENT3 snapshots the saved bp and return address, and
// a return compares them, so a forged slot aborts instead of running on a bad
// frame. Records of frames a longjmp discarded sit at or below the live bp and
// are dropped lazily; a nested vm_eval restarts the stack, so it never prunes
// below comptime_frames.base. Each thread has its own list (ExecState).
static void comptime_frame_push(VirtualMachine *vm) {
    ComptimeFrames *cf = &vm->comptime_frames;
    while (cf->len > cf->base && cf->v[cf->len - 1].bp <= vm->bp)
        cf->len--;
    if (cf->len == cf->cap) {
        int                   cap = cf->cap ? cf->cap * 2 : 64;
        struct ComptimeFrame *p   = realloc(cf->v, (size_t)cap * sizeof(*p));
        if (!p)
            return;
        cf->v   = p;
        cf->cap = cap;
    }
    cf->v[cf->len++] = (struct ComptimeFrame){vm->bp, vm->bp[0], vm->bp[1]};
}

// Pops the current frame's record; a missing or mismatched one is a forged
// frame. A failed push leaves no record, so allocation failure also aborts.
static int comptime_frame_check(VirtualMachine *vm) {
    ComptimeFrames *cf = &vm->comptime_frames;
    while (cf->len > cf->base && cf->v[cf->len - 1].bp < vm->bp)
        cf->len--;
    struct ComptimeFrame *f = cf->len > cf->base ? &cf->v[cf->len - 1] : NULL;
    if (!f || f->bp != vm->bp || vm->bp[0] != f->saved_bp ||
        vm->bp[1] != f->ret_addr)
        return cccc_comptime_abort(vm, "return through a corrupted frame");
    cf->len--;
    return 0;
}

static inline int op_ENT3_fn(VirtualMachine *vm) {
    // Enter function: [ENT3] [stack_size:32|spill_param_count:32]
    // [f32_param_mask:32|float_param_mask:32]
    // Creates new stack frame and copies register and stack-passed arguments to
    // parameter slots.
    long long          operands          = cc_read_i64(vm);
    int                stack_size        = (int)(operands & 0xFFFFFFFF);
    int                spill_param_count = (int)((operands >> 32) & 0xFFFFFFFF);
    unsigned long long masks             = (unsigned long long)cc_read_i64(vm);
    unsigned int float_param_mask = (unsigned int)(masks & 0xFFFFFFFFu);
    unsigned int f32_param_mask   = (unsigned int)(masks >> 32);

    int total_slots = stack_size + 1;
    if (check_stack_overflow(vm, total_slots))
        return -1;

    // Save old base pointer
    *--vm->sp = (long long)vm->bp;
    vm->bp    = vm->sp;

    if (__builtin_expect(vm->comptime_depth != 0, 0))
        comptime_frame_push(vm);

    if (__builtin_expect(vm->dbg.frame_records_on, 0))
        frame_record_push(vm);

    // Record this frame's own mark (depth -1) unconditionally: any
    // VLA-declaring block anywhere in this frame's body needs a mark to
    // release from at LEV3/HREL.
    heap_marks_push(vm, vm->bp, -1);

    // Allocate space for local variables AND parameters
    // Parameters are now stored at negative offsets like locals.
    vm->sp = vm->sp - stack_size;

    // Copy arguments to their stack slots.
    // Parameters are at bp[-1], bp[-2], ... bp[-spill_param_count].
    // Slots 0-7 come from REG_Ai/FREG_Ai depending on
    // float_param_mask. Slots 8+ were pushed by the caller and are visible at
    // bp[+2], bp[+3], ... We need separate int and float register indices
    int int_reg_idx   = 0;
    int float_reg_idx = 0;
    for (int i = 0; i < spill_param_count; i++) {
        long long *param_slot = vm->bp - 1 - i;

        if (i >= 8) {
            *param_slot = vm->bp[2 + (i - 8)];
        } else if (float_param_mask & (1LL << i)) {
            // Float parameter - copy from fregs[]
            if (f32_param_mask & (1u << i)) {
                *(float *)param_slot =
                    cccc_freg_get_f32(vm, FREG_A0 + float_reg_idx);
            } else {
                *param_slot = cccc_freg_raw_f64(vm, FREG_A0 + float_reg_idx);
            }
            float_reg_idx++;
        } else {
            // Integer parameter - copy from regs[]
            *param_slot = vm->regs[REG_A0 + int_reg_idx];
            int_reg_idx++;
        }
    }

    return 0;
}

static inline int op_LEV3_fn(VirtualMachine *vm) {
    // Leave function: return value already in REG_A0/FREG_A0, restore frame
    // (Caller placed return value in REG_A0 before LEV3)

    // Restore stack pointer to base pointer
    vm->sp = vm->bp;

    if (__builtin_expect(vm->comptime_depth != 0, 0) &&
        comptime_frame_check(vm))
        return -1;

    // Free this frame's alloca/VLA storage (and any of its blocks' storage a
    // skipped HREL left behind) before bp is overwritten below.
    int frame_mark;
    if (heap_marks_pop_frame(vm, &frame_mark))
        frame_allocs_release(vm, frame_mark, HEAP_SWEEP_FRAME_AND_ALLOCA);

    // Restore old base pointer
    vm->bp = (long long *)*vm->sp++;

    // Get return address
    long long ret_addr = *vm->sp++;

    // Check if returning from main (ret_addr == 0)
    if (ret_addr == 0) {
        vm->pc = CCCC_INVALID_PC; // Signal end of execution
        return 0;
    }

    vm->pc = (Pc)ret_addr;
    return 0;
}

// ========== 3-Register Floating-Point Arithmetic ==========

static inline int op_FADD3_fn(VirtualMachine *vm) {
    // fregs[rd] = fregs[rs1] + fregs[rs2]
    // Format: [FADD3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    cccc_freg_set_f64(vm, rd,
                      cccc_freg_get_f64(vm, rs1) + cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FSUB3_fn(VirtualMachine *vm) {
    // fregs[rd] = fregs[rs1] - fregs[rs2]
    // Format: [FSUB3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    cccc_freg_set_f64(vm, rd,
                      cccc_freg_get_f64(vm, rs1) - cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FMUL3_fn(VirtualMachine *vm) {
    // fregs[rd] = fregs[rs1] * fregs[rs2]
    // Format: [FMUL3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    cccc_freg_set_f64(vm, rd,
                      cccc_freg_get_f64(vm, rs1) * cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FDIV3_fn(VirtualMachine *vm) {
    // fregs[rd] = fregs[rs1] / fregs[rs2]
    // Format: [FDIV3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    // IEEE-754 finite/0.0 is well-defined (a correctly-signed infinity,
    // raising FE_DIVBYZERO) and 0.0/0.0 is NaN (raising FE_INVALID) --
    // neither is UB, unlike integer division by zero, so this is a plain
    // divide by default. -ftrap-fp-divzero opts back into the old
    // abort-on-any-zero-divisor behavior for debugging.
    if ((vm->flags & CCCC_TRAP_FP_DIVZERO) &&
        cccc_freg_get_f64(vm, rs2) == 0.0) {
        printf("\n========== DIVISION BY ZERO ==========\n");
        printf("Floating-point division by zero detected!\n");
        printf("PC offset: %lld\n", (long long)(vm->pc - 1));
        printf("======================================\n");
        return -1;
    }

    cccc_freg_set_f64(vm, rd,
                      cccc_freg_get_f64(vm, rs1) / cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FMOV3_fn(VirtualMachine *vm) {
    // fregs[rd] = fregs[rs1]
    // Format: [FMOV3] [rd:8|rs1:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);

    vm->fregs[rd] = vm->fregs[rs1];
    return 0;
}

static inline int op_FNEG3_fn(VirtualMachine *vm) {
    // fregs[rd] = -fregs[rs1]
    // Format: [FNEG3] [rd:8|rs1:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);

    cccc_freg_set_f64(vm, rd, -cccc_freg_get_f64(vm, rs1));
    return 0;
}

static inline int op_FADD3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    cccc_freg_set_f32(vm, rd,
                      cccc_freg_get_f32(vm, rs1) + cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FSUB3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    cccc_freg_set_f32(vm, rd,
                      cccc_freg_get_f32(vm, rs1) - cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FMUL3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    cccc_freg_set_f32(vm, rd,
                      cccc_freg_get_f32(vm, rs1) * cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FDIV3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    // See op_FDIV3_fn above -- IEEE-754 finite/0.0 division is well-defined,
    // not UB, so this only traps when explicitly opted in.
    if ((vm->flags & CCCC_TRAP_FP_DIVZERO) &&
        cccc_freg_get_f32(vm, rs2) == 0.0f) {
        printf("\n========== DIVISION BY ZERO ==========\n");
        printf("Floating-point division by zero detected!\n");
        printf("PC offset: %lld\n", (long long)(vm->pc - 1));
        printf("======================================\n");
        return -1;
    }

    cccc_freg_set_f32(vm, rd,
                      cccc_freg_get_f32(vm, rs1) / cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FNEG3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);

    cccc_freg_set_f32(vm, rd, -cccc_freg_get_f32(vm, rs1));
    return 0;
}

// ========== 3-Register Floating-Point Comparisons ==========

static inline int op_FEQ3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] == fregs[rs2])
    // Format: [FEQ3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) == cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FNE3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] != fregs[rs2])
    // Format: [FNE3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) != cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FNZ3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] != 0), NaN is nonzero
    // Format: [FNZ3] [rd:8|rs1:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) != 0.0);
    return 0;
}

static inline int op_FNZ3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) != 0.0f);
    return 0;
}

static inline int op_FLT3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] < fregs[rs2])
    // Format: [FLT3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) < cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FLE3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] <= fregs[rs2])
    // Format: [FLE3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) <= cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FGT3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] > fregs[rs2])
    // Format: [FGT3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) > cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FGE3_fn(VirtualMachine *vm) {
    // regs[rd] = (fregs[rs1] >= fregs[rs2])
    // Format: [FGE3] [rd:8|rs1:8|rs2:8|unused:40]
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);

    vm->regs[rd] = (cccc_freg_get_f64(vm, rs1) >= cccc_freg_get_f64(vm, rs2));
    return 0;
}

static inline int op_FEQ3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) == cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FNE3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) != cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FLT3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) < cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FLE3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) <= cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FGT3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) > cccc_freg_get_f32(vm, rs2));
    return 0;
}

static inline int op_FGE3_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    vm->regs[rd] = (cccc_freg_get_f32(vm, rs1) >= cccc_freg_get_f32(vm, rs2));
    return 0;
}

// ========== Internal Operations ==========

static inline int op_ADDI3_fn(VirtualMachine *vm) {
    // Add immediate: regs[rd] = regs[rs1] + immediate
    // Format: [ADDI3] [rd:8|rs1:8|unused:48] [immediate:64]
    // Used for struct offset calculations: struct_addr + offset
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);
    long long imm = cc_read_i64(vm);

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)((unsigned long long)vm->regs[rs1] +
                                   (unsigned long long)imm);
    return 0;
}

static inline int op_NEG3_fn(VirtualMachine *vm) {
    // Integer negation: regs[rd] = -regs[rs1]
    // Format: [NEG3] [rd:8|rs1:8|unused:48]
    // Replaces PUSH/-1/MUL pattern for ND_NEG
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)(0ULL - (unsigned long long)vm->regs[rs1]);
    return 0;
}

// ========== Register-Based Load/Store ==========

// Guest memory access goes through these memcpy helpers rather than a direct
// `*(T*)guest_ptr` cast: the guest can hold a pointer of any alignment (packed
// structs, char-buffer aliasing, flexible array members), and dereferencing it
// as a wider type is undefined behaviour on the host — it happens to work on
// aarch64/x86_64 but UBSan flags it and it would SIGBUS on strict-alignment
// targets. __builtin_memcpy of a constant size lowers to the same single
// load/store the compiler would emit for an aligned access. The signed integer
// loads return long long so the narrow->wide conversion sign-extends, matching
// the original `*(short*)`/`*(int*)` semantics.
//
// The atomic-tagged opcodes (ALDR/ASTR/AXCHG/ACAS) keep direct derefs: C
// atomics require natural alignment, so an unaligned atomic is a guest-program
// bug, not something the VM should silently paper over.
static inline long long ld_i16(const void *p) {
    short v;
    __builtin_memcpy(&v, p, 2);
    return v;
}
static inline long long ld_i32(const void *p) {
    int v;
    __builtin_memcpy(&v, p, 4);
    return v;
}
static inline long long ld_u8(const void *p) {
    return *(const unsigned char *)p;
}
static inline long long ld_u32(const void *p) {
    unsigned v;
    __builtin_memcpy(&v, p, 4);
    return v;
}
static inline long long ld_i64(const void *p) {
    long long v;
    __builtin_memcpy(&v, p, 8);
    return v;
}
static inline void st_i16(void *p, long long v) {
    short x = (short)v;
    __builtin_memcpy(p, &x, 2);
}
static inline void st_i32(void *p, long long v) {
    int x = (int)v;
    __builtin_memcpy(p, &x, 4);
}
static inline void st_i64(void *p, long long v) {
    __builtin_memcpy(p, &v, 8);
}
static inline double ld_f64(const void *p) {
    double v;
    __builtin_memcpy(&v, p, 8);
    return v;
}
static inline float ld_f32(const void *p) {
    float v;
    __builtin_memcpy(&v, p, 4);
    return v;
}
static inline void st_f64(void *p, double v) {
    __builtin_memcpy(p, &v, 8);
}
static inline void st_f32(void *p, float v) {
    __builtin_memcpy(p, &v, 4);
}

static inline int op_LDR_B_fn(VirtualMachine *vm) {
    // Load byte (sign-extend): regs[rd] = *(char*)regs[rs]
    // Format: [LDR_B] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    race_access(vm, (void *)vm->regs[rs], 1, RACE_READ);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 1, WATCH_READ);
    if (rd != REG_ZERO) {
        COMPTIME_CONTAIN(vm, vm->regs[rs], 1, false);
        vm->regs[rd] = *(signed char *)vm->regs[rs];
    }
    return 0;
}

static inline int op_LDR_H_fn(VirtualMachine *vm) {
    // Load halfword (sign-extend): regs[rd] = *(short*)regs[rs]
    // Format: [LDR_H] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    race_access(vm, (void *)vm->regs[rs], 2, RACE_READ);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 2, WATCH_READ);
    if (rd != REG_ZERO) {
        COMPTIME_CONTAIN(vm, vm->regs[rs], 2, false);
        vm->regs[rd] = ld_i16((void *)vm->regs[rs]);
    }
    return 0;
}

#define DEFINE_LOAD_U(NAME, SIZE, LOAD)                                        \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs;                                                      \
        DECODE_RR(operands, rd, rs);                                           \
        race_access(vm, (void *)vm->regs[rs], SIZE, RACE_READ);                \
        WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], SIZE, WATCH_READ);          \
        if (rd != REG_ZERO) {                                                  \
            COMPTIME_CONTAIN(vm, vm->regs[rs], SIZE, false);                   \
            vm->regs[rd] = LOAD((void *)vm->regs[rs]);                         \
        }                                                                      \
        return 0;                                                              \
    }

// Zero-extending counterparts of LDR_B / LDR_W.
DEFINE_LOAD_U(LDR_UB, 1, ld_u8)
DEFINE_LOAD_U(LDR_UW, 4, ld_u32)

static inline int op_LDR_W_fn(VirtualMachine *vm) {
    // Load word (sign-extend): regs[rd] = *(int*)regs[rs]
    // Format: [LDR_W] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    race_access(vm, (void *)vm->regs[rs], 4, RACE_READ);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 4, WATCH_READ);
    if (rd != REG_ZERO) {
        COMPTIME_CONTAIN(vm, vm->regs[rs], 4, false);
        vm->regs[rd] = ld_i32((void *)vm->regs[rs]);
    }
    return 0;
}

static inline int op_LDR_D_fn(VirtualMachine *vm) {
    // Load dword: regs[rd] = *(long long*)regs[rs]
    // Format: [LDR_D] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    race_access(vm, (void *)vm->regs[rs], 8, RACE_READ);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 8, WATCH_READ);
    if (rd != REG_ZERO) {
        COMPTIME_CONTAIN(vm, vm->regs[rs], 8, false);
        vm->regs[rd] = ld_i64((void *)vm->regs[rs]);
    }
    return 0;
}

static inline int op_STR_B_fn(VirtualMachine *vm) {
    // Store byte: *(char*)regs[rs] = regs[rd]
    // Format: [STR_B] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 1, true);
    race_access(vm, (void *)vm->regs[rs], 1, RACE_WRITE);
    *(char *)vm->regs[rs] = (char)vm->regs[rd];
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 1, WATCH_WRITE);
    return 0;
}

static inline int op_STR_H_fn(VirtualMachine *vm) {
    // Store halfword: *(short*)regs[rs] = regs[rd]
    // Format: [STR_H] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 2, true);
    race_access(vm, (void *)vm->regs[rs], 2, RACE_WRITE);
    st_i16((void *)vm->regs[rs], vm->regs[rd]);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 2, WATCH_WRITE);
    return 0;
}

static inline int op_STR_W_fn(VirtualMachine *vm) {
    // Store word: *(int*)regs[rs] = regs[rd]
    // Format: [STR_W] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 4, true);
    race_access(vm, (void *)vm->regs[rs], 4, RACE_WRITE);
    st_i32((void *)vm->regs[rs], vm->regs[rd]);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 4, WATCH_WRITE);
    return 0;
}

static inline int op_STR_D_fn(VirtualMachine *vm) {
    // Store dword: *(long long*)regs[rs] = regs[rd]
    // Format: [STR_D] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 8, true);
    race_access(vm, (void *)vm->regs[rs], 8, RACE_WRITE);
    st_i64((void *)vm->regs[rs], vm->regs[rd]);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 8, WATCH_WRITE);
    return 0;
}

// ========== Atomic-Tagged Load/Store (ALDR / ASTR) ==========
// width_enc = (size_bytes << 1) | is_unsigned, and under -fthread-safety the
// memory orders above it (race.h)
#define ATOMIC_SIZE(width_enc) ((int)((width_enc) >> 1 & 0xf))

static inline void race_atomic(VirtualMachine *vm, const void *addr,
                               RaceAtomicOp op, long long width_enc) {
    if (__builtin_expect(vm->race_on, 0))
        cc_race_atomic(vm, addr, (size_t)ATOMIC_SIZE(width_enc), op,
                       (int)(width_enc >> RACE_ORDER_SHIFT));
}

static inline int op_ALDR_fn(VirtualMachine *vm) {
    // Atomic-tagged load: rd = *(T*)regs[rs]
    // Format: [ALDR] [rd:8|rs:8|unused:48] [width_enc:64]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long width_enc   = cc_read_i64(vm);
    int       sz          = ATOMIC_SIZE(width_enc);
    int       is_unsigned = (int)(width_enc & 1);

    void     *addr        = (void *)vm->regs[rs];
    COMPTIME_CONTAIN(vm, addr, sz, false);
    race_atomic(vm, addr, RACE_LOAD, width_enc);
    WATCHPOINT_CHECK(vm, addr, sz, WATCH_READ);
    if (rd != REG_ZERO) {
        switch (sz) {
            case 1:
                vm->regs[rd] = is_unsigned ? (long long)*(unsigned char *)addr
                                           : (long long)*(signed char *)addr;
                break;
            case 2:
                vm->regs[rd] = is_unsigned ? (long long)*(unsigned short *)addr
                                           : (long long)*(short *)addr;
                break;
            case 4:
                vm->regs[rd] = is_unsigned ? (long long)*(unsigned int *)addr
                                           : (long long)*(int *)addr;
                break;
            default: /* sz == 8 */
                vm->regs[rd] = *(long long *)addr;
                break;
        }
    }
    return 0;
}

static inline int op_ASTR_fn(VirtualMachine *vm) {
    // Atomic-tagged store: *(T*)regs[rs] = regs[rd]
    // Format: [ASTR] [rd:8|rs:8|unused:48] [width_enc:64]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long width_enc = cc_read_i64(vm);
    int       sz        = ATOMIC_SIZE(width_enc);

    void     *addr      = (void *)vm->regs[rs];
    COMPTIME_CONTAIN(vm, addr, sz, true);
    race_atomic(vm, addr, RACE_STORE, width_enc);
    switch (sz) {
        case 1:
            *(char *)addr = (char)vm->regs[rd];
            break;
        case 2:
            *(short *)addr = (short)vm->regs[rd];
            break;
        case 4:
            *(int *)addr = (int)vm->regs[rd];
            break;
        default: /* sz == 8 */
            *(long long *)addr = vm->regs[rd];
            break;
    }
    WATCHPOINT_CHECK(vm, addr, sz, WATCH_WRITE);
    return 0;
}

// ========== Atomic Exchange / CAS (AXCHG / ACAS) ==========
// Operands pre-loaded in REG_A0..A2 by codegen (same convention as IOVFL).
// The VM GIL guarantees atomicity w.r.t. other VM threads.

static inline int op_AXCHG_fn(VirtualMachine *vm) {
    // atomic_exchange: old = *(T*)A0; *(T*)A0 = (T)A1; A0 = old
    // Format: [AXCHG] [width_enc:64]
    long long width_enc   = cc_read_i64(vm);
    int       sz          = ATOMIC_SIZE(width_enc);
    int       is_unsigned = (int)(width_enc & 1);

    void     *addr        = (void *)vm->regs[REG_A0];
    long long new_val     = vm->regs[REG_A1];
    long long old_val;

    COMPTIME_CONTAIN(vm, addr, sz, true);
    race_atomic(vm, addr, RACE_RMW, width_enc);
    switch (sz) {
        case 1:
            old_val       = is_unsigned ? (long long)*(unsigned char *)addr
                                        : (long long)*(signed char *)addr;
            *(char *)addr = (char)new_val;
            break;
        case 2:
            old_val        = is_unsigned ? (long long)*(unsigned short *)addr
                                         : (long long)*(short *)addr;
            *(short *)addr = (short)new_val;
            break;
        case 4:
            old_val      = is_unsigned ? (long long)*(unsigned int *)addr
                                       : (long long)*(int *)addr;
            *(int *)addr = (int)new_val;
            break;
        default: /* sz == 8 */
            old_val            = *(long long *)addr;
            *(long long *)addr = new_val;
            break;
    }
    vm->regs[REG_A0] = old_val;
    return 0;
}

static inline int op_ACAS_fn(VirtualMachine *vm) {
    // compare_and_swap:
    //   A0 = T*  (pointer to atomic variable)
    //   A1 = T*  (pointer to expected value; updated on failure)
    //   A2 = T   (desired value)
    // If *(T*)A0 == *(T*)A1: store A2 to *A0, return 1 in A0.
    // Else:                  store current *A0 to *A1, return 0 in A0.
    // Format: [ACAS] [width_enc:64]
    long long width_enc = cc_read_i64(vm);
    int       sz        = ATOMIC_SIZE(width_enc);

    void     *obj_ptr   = (void *)vm->regs[REG_A0]; // T* — the atomic variable
    void     *exp_ptr   = (void *)vm->regs[REG_A1]; // T* — pointer to expected
    long long desired   = vm->regs[REG_A2];

    COMPTIME_CONTAIN(vm, obj_ptr, sz, true);
    COMPTIME_CONTAIN(vm, exp_ptr, sz, true);
    if (__builtin_expect(vm->race_on, 0)) {
        bool stores = memcmp(obj_ptr, exp_ptr, (size_t)sz) == 0;
        cc_race_atomic(vm, obj_ptr, (size_t)sz, stores ? RACE_RMW : RACE_LOAD,
                       (int)(width_enc >> (stores ? RACE_ORDER_SHIFT
                                                  : RACE_FAIL_ORDER_SHIFT)));
        cc_race_access(vm, exp_ptr, (size_t)sz,
                       stores ? RACE_READ : RACE_WRITE);
    }
    int success = 0;
    switch (sz) {
        case 1: {
            signed char cur = *(signed char *)obj_ptr;
            if (cur == *(signed char *)exp_ptr) {
                *(char *)obj_ptr = (char)desired;
                success          = 1;
            } else
                *(char *)exp_ptr = cur;
            break;
        }
        case 2: {
            short cur = *(short *)obj_ptr;
            if (cur == *(short *)exp_ptr) {
                *(short *)obj_ptr = (short)desired;
                success           = 1;
            } else
                *(short *)exp_ptr = cur;
            break;
        }
        case 4: {
            int cur = *(int *)obj_ptr;
            if (cur == *(int *)exp_ptr) {
                *(int *)obj_ptr = (int)desired;
                success         = 1;
            } else
                *(int *)exp_ptr = cur;
            break;
        }
        default: { /* sz == 8 */
            long long cur = *(long long *)obj_ptr;
            if (cur == *(long long *)exp_ptr) {
                *(long long *)obj_ptr = desired;
                success               = 1;
            } else
                *(long long *)exp_ptr = cur;
            break;
        }
    }
    vm->regs[REG_A0] = success;
    return 0;
}

static inline int op_FLDR_fn(VirtualMachine *vm) {
    // Float load: fregs[rd] = *(double*)regs[rs]
    // Format: [FLDR] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 8, false);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 8, WATCH_READ);
    race_access(vm, (void *)vm->regs[rs], 8, RACE_READ);
    cccc_freg_set_f64(vm, rd, ld_f64((void *)vm->regs[rs]));
    return 0;
}

static inline int op_FSTR_fn(VirtualMachine *vm) {
    // Float store: *(double*)regs[rs] = fregs[rd]
    // Format: [FSTR] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 8, true);
    race_access(vm, (void *)vm->regs[rs], 8, RACE_WRITE);
    st_f64((void *)vm->regs[rs], cccc_freg_get_f64(vm, rd));
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 8, WATCH_WRITE);
    return 0;
}

static inline int op_FLDR_F32_fn(VirtualMachine *vm) {
    // Float32 load: fregs[rd] = *(float*)regs[rs]
    // Format: [FLDR_F32] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 4, false);
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 4, WATCH_READ);
    race_access(vm, (void *)vm->regs[rs], 4, RACE_READ);
    cccc_freg_set_f32(vm, rd, ld_f32((void *)vm->regs[rs]));
    return 0;
}

static inline int op_FSTR_F32_fn(VirtualMachine *vm) {
    // Float32 store: *(float*)regs[rs] = (float)fregs[rd]
    // Format: [FSTR_F32] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    COMPTIME_CONTAIN(vm, vm->regs[rs], 4, true);
    race_access(vm, (void *)vm->regs[rs], 4, RACE_WRITE);
    st_f32((void *)vm->regs[rs], cccc_freg_get_f32(vm, rd));
    WATCHPOINT_CHECK(vm, (void *)vm->regs[rs], 4, WATCH_WRITE);
    return 0;
}

static inline int op_FROUND_F32_fn(VirtualMachine *vm) {
    // Float32 round: fregs[rd] = (float)fregs[rs]
    // Format: [FROUND_F32] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_convert_f32(vm, rd, rs);
    return 0;
}

static inline int op_LEA3_fn(VirtualMachine *vm) {
    // Load effective address: regs[rd] = bp + immediate
    // Format: [LEA3] [rd:8|align_log:3|unused] [immediate:64]
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    int align_log = (int)((operands >> LEA3_ALIGN_SHIFT) & LEA3_ALIGN_MASK);
    long long offset    = cc_read_i64(vm);

    if (rd != REG_ZERO) {
        long long addr = (long long)(vm->bp + offset);
        if (align_log)
            addr = cc_align_up_ll(addr, 8LL << align_log);
        vm->regs[rd] = addr;
    }
    return 0;
}

static inline int op_RETADDR_fn(VirtualMachine *vm) {
    // Return address of the nth caller frame.
    // Format: [RETADDR] [rd:8|unused:56] [level:i64]
    //
    // Frame layout (established by ENT3 / CALL):
    //   frame[+1]  <- return address (pushed by CALL before ENT3)
    //   frame[+0]  <- saved old_bp   (pushed by ENT3; vm->bp points here)
    //
    // For level 0:  regs[rd] = vm->bp[+1]    (current frame's ret addr)
    // For level n:  walk n saved-bp links up, then read frame[+1]
    // Returns NULL (0) if the walk exits the live stack (past outermost frame).
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long  level = cc_read_i64(vm);

    long long *frame = vm->bp;

    for (long long i = 0; i < level; i++) {
        // frame[0] is the saved old_bp; load it to step up one frame
        long long *next = (long long *)frame[0];
        // Bounds-check: next must be within the live stack region
        if (next < vm->sp || next >= vm->initial_sp) {
            // Past the outermost frame — return NULL
            if (rd != REG_ZERO)
                vm->regs[rd] = 0;
            return 0;
        }
        frame = next;
    }

    // frame[+1] holds the return address for this frame
    if (rd != REG_ZERO)
        vm->regs[rd] = frame[1];
    return 0;
}

static inline int op_I2F3_fn(VirtualMachine *vm) {
    // Int to float: fregs[rd] = (double)regs[rs]
    // Format: [I2F3] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_f64(vm, rd, (double)vm->regs[rs]);
    return 0;
}

static inline int op_I2F3_F32_fn(VirtualMachine *vm) {
    // Int to float: fregs[rd] = (float)regs[rs]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_f32(vm, rd, (float)vm->regs[rs]);
    return 0;
}

static inline int op_F2I3_fn(VirtualMachine *vm) {
    // Float to int: regs[rd] = (long long)fregs[rs], saturating on
    // NaN/out-of-range with FE_INVALID raised -- see
    // cccc_f64_to_i64 in internal.h for why a bare cast is UB here.
    // Format: [F2I3] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = cccc_f64_to_i64(cccc_freg_get_f64(vm, rs));
    return 0;
}

static inline int op_F2I3_F32_fn(VirtualMachine *vm) {
    // Float to int: regs[rd] = (long long)fregs[rs], saturating.
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = cccc_f32_to_i64(cccc_freg_get_f32(vm, rs));
    return 0;
}

static inline int op_U2F3_fn(VirtualMachine *vm) {
    // Unsigned int to float: fregs[rd] = (double)(unsigned long long)regs[rs]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_f64(vm, rd, (double)(unsigned long long)vm->regs[rs]);
    return 0;
}

static inline int op_F2U3_fn(VirtualMachine *vm) {
    // Float to unsigned int: regs[rd] = (unsigned long long)fregs[rs],
    // saturating on NaN/out-of-range with FE_INVALID raised -- see
    // cccc_f64_to_u64 in internal.h for why a bare cast is UB here.
    // Format: [F2U3] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)cccc_f64_to_u64(cccc_freg_get_f64(vm, rs));
    return 0;
}

static inline int op_U2F3_F32_fn(VirtualMachine *vm) {
    // Unsigned int to float: fregs[rd] = (float)(unsigned long long)regs[rs]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_f32(vm, rd, (float)(unsigned long long)vm->regs[rs]);
    return 0;
}

static inline int op_F2U3_F32_fn(VirtualMachine *vm) {
    // Float to unsigned int: regs[rd] = (unsigned long long)fregs[rs],
    // saturating.
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)cccc_f32_to_u64(cccc_freg_get_f32(vm, rs));
    return 0;
}

static inline int op_FR2R_fn(VirtualMachine *vm) {
    // Float register to integer register (bit-pattern transfer, no conversion)
    // Format: [FR2R] [rd:8|rs:8|unused:48]
    // Copies the raw IEEE 754 bits of the double to an integer register
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO) {
        vm->regs[rd] = cccc_freg_raw_f64(vm, rs);
    }
    return 0;
}

static inline int op_FR2R_F32_fn(VirtualMachine *vm) {
    // Float register to integer register (raw f32 payload bits)
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = (unsigned int)cccc_freg_raw_f32(vm, rs);
    return 0;
}

static inline int op_R2FR_fn(VirtualMachine *vm) {
    // Integer register to float register (bit-pattern transfer, no conversion)
    // Format: [R2FR] [rd:8|rs:8|unused:48]
    // Copies the raw bits from integer register to a double (reverse of FR2R)
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_raw_f64(vm, rd, vm->regs[rs]);
    return 0;
}

static inline int op_R2FR_F32_fn(VirtualMachine *vm) {
    // Integer register to float register (raw f32 payload bits)
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_raw_f32(vm, rd, (int)vm->regs[rs]);
    return 0;
}

static inline int op_H2FR_fn(VirtualMachine *vm) {
    // _Float16 bits in an integer register to a double: fregs[rd] = (double)h
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    cccc_freg_set_f64(vm, rd, cccc_f16_to_double((uint16_t)vm->regs[rs]));
    return 0;
}

static inline int op_FR2H_fn(VirtualMachine *vm) {
    // Round a double to _Float16: regs[rd] = bits of (_Float16)fregs[rs]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = cccc_f16_from_double(cccc_freg_get_f64(vm, rs));
    return 0;
}

static inline int op_JZ3_fn(VirtualMachine *vm) {
    // Branch if zero: if (regs[rs] == 0) pc = target
    // Format: [JZ3] [rs:8|unused:24] [target:32]
    long long operands = cc_read_word(vm);
    int       rs;
    DECODE_R(operands, rs);
    Pc target = cc_read_word(vm);

    if (vm->regs[rs] == 0)
        vm->pc = target;
    return 0;
}

static inline int op_JNZ3_fn(VirtualMachine *vm) {
    // Branch if non-zero: if (regs[rs] != 0) pc = target
    // Format: [JNZ3] [rs:8|unused:24] [target:32]
    long long operands = cc_read_word(vm);
    int       rs;
    DECODE_R(operands, rs);
    Pc target = cc_read_word(vm);

    if (vm->regs[rs] != 0)
        vm->pc = target;
    return 0;
}

static inline int op_NOT3_fn(VirtualMachine *vm) {
    // Logical not: regs[rd] = !regs[rs]
    // Format: [NOT3] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = !vm->regs[rs];
    return 0;
}

static inline int op_BNOT3_fn(VirtualMachine *vm) {
    // Bitwise not: regs[rd] = ~regs[rs]
    // Format: [BNOT3] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);

    if (rd != REG_ZERO)
        vm->regs[rd] = ~vm->regs[rs];
    return 0;
}

// ========== Control Flow Opcodes ==========

static inline int op_JMP_fn(VirtualMachine *vm) {
    vm->pc = cc_read_word(vm);
    return 0;
}

static inline int op_CALL_fn(VirtualMachine *vm) {
    // Call subroutine: push the return address
    Pc        target   = cc_read_word(vm);
    long long ret_addr = (long long)vm->pc;

    if (check_stack_overflow(vm, 1))
        return -1;
    *--vm->sp = ret_addr;
    vm->pc = target;
    return 0;
}

static inline int op_CALLT_fn(VirtualMachine *vm) {
    // Tail call: unwind current frame without popping return address.
    // The return address from the original CALL remains on the stack,
    // so the callee's LEV3 returns directly to our caller.
    Pc target = cc_read_word(vm);

    vm->sp    = vm->bp;

    // The tail-callee's ENT3 snapshots the return slot, so check it here.
    if (__builtin_expect(vm->comptime_depth != 0, 0) &&
        comptime_frame_check(vm))
        return -1;


    // Drop (never release) every heap_marks entry for this bp --
    // both the frame's own ENT3 entry and any surviving block-level HMRK
    // entries. Deliberately NOT a reclaim: the tail-callee's own ENT3 is
    // about to push its own frame entry at this exact same bp (the frame
    // is reused, not freed), and a heap-resident VLA/alloca pointer passed
    // as one of the tail call's own arguments can legally still be read by
    // the callee's can_emit_tail_call guard only rejects a
    // tail-call argument carrying a *stack-frame* address, not a heap
    // pointer, so this storage must be treated as still live. It is freed by
    // an older mark, or by the callee's frame exit.
    int discarded;
    heap_marks_pop_frame(vm, &discarded);

    vm->bp = (long long *)*vm->sp++;

    // sp now points at the return address — leave it in place.

    vm->pc = target;
    return 0;
}

static inline int op_CALLI_fn(VirtualMachine *vm) {
    // Call indirect: function address in register (read from operand)
    long long operands = cc_read_word(vm);
    int       rs       = (int)(operands & 0xFF);
    long long ret_addr = (long long)vm->pc;
    if (vm->regs[rs] == 0) {
        printf("error: call through a null function pointer\n");
        return -1;
    }
    if (check_stack_overflow(vm, 1))
        return -1;
    *--vm->sp = ret_addr;
    Pc target = cc_byte_offset_to_pc(vm->regs[rs]);
    if (target == CCCC_INVALID_PC || target > vm->text_ptr) {
        printf("error: invalid indirect call target: %lld\n", vm->regs[rs]);
        return -1;
    }
    vm->pc = target;
    return 0;
}

static inline long long cc_extend_scalar(long long v, int ext) {
    switch (ext) {
        case 1:
            return (signed char)v;
        case 2:
            return (short)v;
        case 4:
            return (int)v;
        case 1 | CC_EXT_UNSIGNED:
            return (unsigned char)v;
        case 2 | CC_EXT_UNSIGNED:
            return (unsigned short)v;
        default:
            return (unsigned int)v;
    }
}

static inline int op_CALLN_fn(VirtualMachine *vm) {
    long long operands       = cc_read_word(vm);
    int       rs             = (int)(operands & 0xFF);
    int       ret_ext        = (int)((operands >> CALLN_EXT_SHIFT) & 0xFF);
    InstrWord meta           = cc_read_word(vm);
    int       actual_nargs   = (int)(meta & 0x7FFF);
    int       returns_half   = (int)((meta >> 15) & 1);
    int       returns_double = (int)((meta >> 16) & 1);
    int       returns_float  = (int)((meta >> 17) & 1);
    // callsite-declared variadic shape, so both the
    // DynamicSymbol and FFI-token branches below can tell fixed flonum
    // params (FREG_A0+) from variadic-tail doubles (bit pattern in
    // REG_A0+) and thread is_variadic through to the FFI ABI. See
    // src/codegen.c's CALLN emitter for the bit layout.
    int            callsite_is_variadic       = (int)((meta >> 18) & 1);
    int            callsite_fixed_param_count = (int)((meta >> 19) & 0x1FFF);
    uint64_t       double_arg_mask            = (uint64_t)cc_read_i64(vm);
    uint64_t       float_arg_mask             = (uint64_t)cc_read_i64(vm);
    uint64_t       half_arg_mask              = (uint64_t)cc_read_i64(vm);
    int            sig_index                  = (int)cc_read_word(vm);

    long long      target_value               = vm->regs[rs];
    DynamicSymbol *sym          = cccc_find_dynamic_symbol(vm, target_value);
    bool           is_ffi_token = !sym && target_value <= CCCC_FFI_TOKEN_BASE;
    ForeignFunc   *ff           = NULL;
    if (is_ffi_token) {
        int ffi_idx = (int)(CCCC_FFI_TOKEN_BASE - target_value);
        if (ffi_idx >= 0 && ffi_idx < vm->compiler.ffi_count)
            ff = &vm->compiler.ffi_table[ffi_idx];
        else
            is_ffi_token = false;
    }

    if (sym || ff) {
        // Registered libc wrappers take structs by pointer themselves; only
        // host code compiled by someone else needs the by-value description.
        const FfiSig *sig = NULL;
        if (sig_index && (sym || ff->is_dynamic_placeholder)) {
            sig = vm->compiler.ffi_sigs[sig_index - 1];
            if (sig->reject) {
                printf("error: %s\n", sig->reject);
                return -1;
            }
        }

        enum { CALLN_STACK_ARG_SLOTS = 32 };
        long long  stack_args_buf[CALLN_STACK_ARG_SLOTS];
        long long *heap_args = NULL;
        long long *args      = stack_args_buf;
        if (actual_nargs > CALLN_STACK_ARG_SLOTS) {
            heap_args = malloc((size_t)actual_nargs * sizeof(long long));
            if (!heap_args) {
                printf("error: failed to allocate args for native call\n");
                return -1;
            }
            args = heap_args;
        }

        // Layout comes from the callsite (what codegen actually emitted),
        // not from the FFI registration -- the two can diverge if the
        // guest declares the pointer with a different arity than the
        // registration.
        int int_reg_idx = 0;
        int fp_reg_idx  = 0;
        for (int i = 0; i < actual_nargs; i++) {
            bool is_tail_double =
                callsite_is_variadic && i >= callsite_fixed_param_count;
            if (i < 64 && (half_arg_mask & (1ULL << i))) {
                // A half is its bits in an integer register or stack slot;
                // a host takes it as a float carrying those 16 bits.
                long long bits =
                    i >= 8 ? vm->sp[i - 8] : vm->regs[REG_A0 + int_reg_idx++];
                args[i]         = (long long)(unsigned short)bits;
                float_arg_mask |= 1ULL << i;
            } else if (i >= 8) {
                args[i] = vm->sp[i - 8];
            } else if (i < 64 && (float_arg_mask & (1ULL << i)) &&
                       !(double_arg_mask & (1ULL << i))) {
                args[i] = (long long)(unsigned int)cccc_freg_raw_f32(
                    vm, FREG_A0 + fp_reg_idx++);
            } else if (i < 64 && (double_arg_mask & (1ULL << i)) &&
                       !is_tail_double) {
                args[i] = cccc_freg_raw_f64(vm, FREG_A0 + fp_reg_idx++);
            } else {
                args[i] = vm->regs[REG_A0 + int_reg_idx++];
            }
        }

        // ABI (variadic-ness, fixed arg count for ffi_prep_cif_var) comes
        // from the registration when we have one; a dlsym'd symbol has no
        // registration, so it falls back to what the callsite declared.

        int rc;
        if (ff) {
            rc = cccc_call_native_function(
                vm, ff->func_ptr, ff->name, args, actual_nargs, double_arg_mask,
                float_arg_mask, ff->returns_double, ff->returns_float,
                ff->is_variadic, ff->num_fixed_args, sig,
                ff->is_dynamic_placeholder, &ff->verdict);
        } else {
            rc = cccc_call_native_function(
                vm, sym->func_ptr, sym->name, args, actual_nargs,
                double_arg_mask, float_arg_mask, returns_double,
                returns_float || returns_half, callsite_is_variadic,
                callsite_is_variadic ? callsite_fixed_param_count
                                     : actual_nargs,
                sig, true, &sym->verdict);
        }
        free(heap_args);
        if (returns_half && rc == 0)
            vm->regs[REG_A0] =
                (long long)(unsigned short)cccc_freg_raw_f32(vm, FREG_A0);
        else if (ret_ext && rc == 0)
            vm->regs[REG_A0] = cc_extend_scalar(vm->regs[REG_A0], ret_ext);
        return rc;
    }

    long long ret_addr = (long long)vm->pc;
    if (target_value == 0) {
        printf("error: call through a null function pointer\n");
        return -1;
    }
    if (check_stack_overflow(vm, 1))
        return -1;
    *--vm->sp = ret_addr;
    Pc target = cc_byte_offset_to_pc(target_value);
    if (target == CCCC_INVALID_PC || target > vm->text_ptr)
        target = cc_guest_fn_entry(vm, target_value);
    if (target == CCCC_INVALID_PC) {
        printf("error: invalid indirect call target: %lld\n", target_value);
        return -1;
    }
    vm->pc = target;
    return 0;
}

static inline int op_JMPT_fn(VirtualMachine *vm) {
    Pc        table_pc   = cc_read_word(vm);
    InstrWord count      = cc_read_word(vm);
    Pc        default_pc = cc_read_word(vm);
    long long index      = vm->regs[REG_A0];
    if (index < 0 || index >= (long long)count) {
        vm->pc = default_pc;
        return 0;
    }
    vm->pc = vm->text_seg[table_pc + (Pc)index];
    return 0;
}

static inline int op_JMPI_fn(VirtualMachine *vm) {
    // Jump indirect - address in register specified by operand
    // Format: [JMPI] [rs:8|unused:56]
    long long operands = cc_read_word(vm);
    int       rs;
    DECODE_R(operands, rs);
    long long target_value = vm->regs[rs];

    // JMPI (computed goto: `goto *expr`) carries a single operand word --
    // no per-callsite nargs/masks the way CALL/CALLN do -- so there is no
    // sound way to dispatch a foreign function from here. A target
    // landing on a dlopen'd symbol or an FFI token means the guest took
    // the address of a foreign function and jumped to it directly, which
    // is not a supported use of computed goto; report it instead of
    // silently calling with zero (and possibly wrong-ABI) arguments.
    if (cccc_find_dynamic_symbol(vm, target_value) ||
        target_value <= CCCC_FFI_TOKEN_BASE) {
        printf("error: indirect jump target is a foreign function pointer\n");
        return -1;
    }

    if (target_value == 0) {
        printf("error: indirect jump to a null address\n");
        return -1;
    }
    Pc target = cc_byte_offset_to_pc(target_value);
    if (target == CCCC_INVALID_PC || target > vm->text_ptr) {
        printf("error: invalid indirect jump target: %lld\n", target_value);
        return -1;
    }
    vm->pc = target;
    return 0;
}

static inline int op_ADJ_fn(VirtualMachine *vm) {
    vm->sp = vm->sp + cc_read_i64(vm);
    return 0;
}

static inline int op_PSH3_fn(VirtualMachine *vm) {
    // Push register value onto stack: *--sp = regs[rs]
    // Format: [PSH3] [rs:8|unused:56]
    long long operands = cc_read_word(vm);
    int       rs;
    DECODE_R(operands, rs);
    // Guard BEFORE the decrement: with PROT_NONE below the committed floor,
    // crossing without growing first produces a hard SIGSEGV.
    if (check_stack_overflow(vm, 1))
        return -1;
    *--vm->sp = vm->regs[rs];
    return 0;
}

static inline int op_POP3_fn(VirtualMachine *vm) {
    // Pop from stack into register: regs[rd] = *sp++
    // Format: [POP3] [rd:8|unused:56]
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    vm->regs[rd] = *vm->sp++;
    return 0;
}

// ========== Type Conversion Opcodes ==========

static inline int op_SX1_fn(VirtualMachine *vm) {
    // Sign extend 1 byte to 8 bytes without depending on host char signedness.
    // Format: [SX1] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    vm->regs[rd] = (long long)(signed char)vm->regs[rs];
    return 0;
}

static inline int op_SX2_fn(VirtualMachine *vm) {
    // Sign extend 2 bytes to 8 bytes: regs[rd] = (long long)(short)regs[rs]
    // Format: [SX2] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    vm->regs[rd] = (long long)(short)vm->regs[rs];
    return 0;
}

static inline int op_SX4_fn(VirtualMachine *vm) {
    // Sign extend 4 bytes to 8 bytes: regs[rd] = (long long)(int)regs[rs]
    // Format: [SX4] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    vm->regs[rd] = (long long)(int)vm->regs[rs];
    return 0;
}

static inline int op_ZX1_fn(VirtualMachine *vm) {
    // Zero extend 1 byte to 8 bytes: regs[rd] = (long long)(unsigned
    // char)regs[rs] Format: [ZX1] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    vm->regs[rd] = (long long)(unsigned char)vm->regs[rs];
    return 0;
}

static inline int op_ZX2_fn(VirtualMachine *vm) {
    // Zero extend 2 bytes to 8 bytes: regs[rd] = (long long)(unsigned
    // short)regs[rs] Format: [ZX2] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    vm->regs[rd] = (long long)(unsigned short)vm->regs[rs];
    return 0;
}

static inline int op_ZX4_fn(VirtualMachine *vm) {
    // Zero extend 4 bytes to 8 bytes: regs[rd] = (long long)(unsigned
    // int)regs[rs] Format: [ZX4] [rd:8|rs:8|unused:48]
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    vm->regs[rd] = (long long)(unsigned int)vm->regs[rs];
    return 0;
}

// ========== Memory Allocation Opcodes ==========

// The VM heap's blocks come from the allocator in heap_alloc.c, which keeps
// its bookkeeping outside the heap. A block is the 16-byte aligned run its
// pointer starts, and a bare `free` of a pointer inside it is rejected.

// Frees the thread's alloca/VLA blocks from index `mark` up. `sweep` selects
// which AllocKinds die: HEAP_SWEEP_VLA_ONLY at block exit (a bare alloca in the
// same block must survive to frame exit), HEAP_SWEEP_FRAME_AND_ALLOCA at frame
// exit and LONGJMP. A kept alloca stays in the list, so the frame's own
// release frees it.
static void frame_allocs_release(VirtualMachine *vm, int mark,
                                 HeapSweepSet sweep) {
    FrameAllocs *fa   = &vm->frame_allocs;
    int          kept = mark;
    for (int i = mark; i < fa->count; i++) {
        HeapBlockInfo info;
        bool          keep =
            sweep == HEAP_SWEEP_VLA_ONLY &&
            heap_alloc_find(vm->heap_alloc, fa->ptrs[i], &info) &&
            info.kind == ALLOC_KIND_ALLOCA;
        if (keep)
            fa->ptrs[kept++] = fa->ptrs[i];
        else
            cc_safety_release_frame(vm, fa->ptrs[i]);
    }
    if (mark < fa->count)
        fa->count = kept;
}

// Tracks a new alloca/VLA block so the frame or block that owns it can free it.
// A block that cannot be tracked (host out of memory) is simply never freed.
static void frame_allocs_push(VirtualMachine *vm, void *ptr) {
    FrameAllocs *fa = &vm->frame_allocs;
    if (fa->count == fa->capacity) {
        int    cap = fa->capacity ? fa->capacity * 2 : 64;
        void **p   = realloc(fa->ptrs, (size_t)cap * sizeof(void *));
        if (!p)
            return;
        fa->ptrs     = p;
        fa->capacity = cap;
    }
    fa->ptrs[fa->count++] = ptr;
}

// Every heap block has at least this alignment: enough for every built-in
// scalar type (__int128), and what the host malloc gives.
#define VM_HEAP_MIN_ALIGN 16

// A heap canary is the 8 bytes after a block's requested bytes; the block's
// rounding always leaves room for it.
#define CANARY_BYTES sizeof(long long)

// Sizes the block to `size` and writes the canary after it.
static void heap_canary_arm(VirtualMachine *vm, void *ptr, size_t size) {
    heap_alloc_resize(vm->heap_alloc, ptr, size);
    heap_alloc_set_canary(vm->heap_alloc, ptr, true);
    memcpy((char *)ptr + size, &vm->stack_canary, CANARY_BYTES);
}

// Reports (and returns true) when the canary after `b`'s bytes was overwritten.
static bool heap_canary_corrupt(VirtualMachine *vm, const HeapBlockInfo *b) {
    long long rear;
    memcpy(&rear, b->base + b->requested, CANARY_BYTES);
    if (rear == vm->stack_canary)
        return false;
    printf("\n========== HEAP CANARY CORRUPTED ==========\n");
    printf("Rear canary overwritten: heap overflow past allocation at "
           "0x%llx\n",
           (long long)b->base);
    printf("Allocation size: %zu bytes\n", b->requested);
    printf("Expected: 0x%llx\n", vm->stack_canary);
    printf("Found:    0x%llx\n", rear);
    printf("===========================================\n");
    return true;
}

// Allocates `requested_size` bytes aligned to `alignment` (a power of two the
// caller has validated, at least VM_HEAP_MIN_ALIGN). `kind` marks what the
// block is (AllocKind): anything other than ALLOC_KIND_USER is compiler-
// internal automatic storage (alloca/VLA via ALCA, or a __block box via ALCB)
// rather than a plain `malloc`-family call.
//
// Returns NULL (without touching any VM register) on invalid size or OOM;
// callers translate that into their own error-reporting convention.
static inline void *vm_heap_alloc_ex(VirtualMachine *vm,
                                     long long       requested_size,
                                     size_t alignment, AllocKind kind) {
    if (requested_size <= 0)
        return NULL;
    bool canary     = kind == ALLOC_KIND_USER && (vm->flags & CCCC_HEAP_CANARIES);
    size_t    bytes = (size_t)requested_size + (canary ? CANARY_BYTES : 0);
    long long pc    = vm->text_seg ? (long long)vm->pc : 0;
    void     *ptr   = heap_alloc_alloc(vm->heap_alloc, bytes, alignment, kind, pc);
    // Freed blocks held back for uaf and tagging make room before it fails.
    while (!ptr && bytes < vm->heap_committed && cc_safety_reclaim(vm))
        ptr = heap_alloc_alloc(vm->heap_alloc, bytes, alignment, kind, pc);
    if (!ptr)
        return NULL;
    if (vm->comptime_depth)
        heap_alloc_set_comptime(vm->heap_alloc, ptr);
    if (canary)
        heap_canary_arm(vm, ptr, (size_t)requested_size);
    if (kind == ALLOC_KIND_USER && (vm->flags & CCCC_MEMORY_POISONING))
        memset(ptr, 0xCD, (size_t)requested_size);
    if (kind == ALLOC_KIND_FRAME || kind == ALLOC_KIND_ALLOCA)
        frame_allocs_push(vm, ptr);
    cc_race_forget(vm, ptr, (size_t)requested_size);
    return ptr;
}

// Plain (non-internal) allocation -- the earlier shape, kept so the
// existing malloc/aligned_alloc/posix_memalign call sites below are
// untouched. Internal automatic storage (alloca/VLA/__block) goes through
// vm_heap_alloc_ex directly with ALLOC_KIND_FRAME/ALLOC_KIND_BLOCK_BOX
// instead.
static inline void *vm_heap_alloc(VirtualMachine *vm,
                                       long long       requested_size,
                                       size_t          alignment) {
    return vm_heap_alloc_ex(vm, requested_size, alignment,
                                 ALLOC_KIND_USER);
}

// Shared by op_MALC_fn (direct `malloc(...)` calls, routed here by codegen's
// is_extern_func_name special-casing) and cccc_ffi_malloc (src/stdlib/
// stdlib.c) -- a bare `malloc` value escaping into a function pointer
// and called indirectly bypasses codegen's syntactic routing entirely, so it
// needs the identical VM-heap-aware implementation available as a plain
// callable function rather than only as register-based opcode glue.
void *cccc_vm_heap_malloc(VirtualMachine *vm, long long requested_size) {
    void *user_ptr =
        vm_heap_alloc(vm, requested_size, VM_HEAP_MIN_ALIGN);
    if (vm->debug_vm && user_ptr) {
        printf("MALC: allocated %zu bytes at 0x%llx\n",
               (size_t)((requested_size + 7) & ~7), (long long)user_ptr);
    }
    return user_ptr;
}

void *cccc_vm_heap_malloc_comptime(VirtualMachine *vm,
                                   long long requested_size) {
    void *p = cccc_vm_heap_malloc(vm, requested_size);
    if (p)
        heap_alloc_set_comptime(vm->heap_alloc, p);
    return p;
}

static inline int op_MALC_fn(VirtualMachine *vm) {
    // malloc: size in REG_A0, return pointer in REG_A0
    long long requested_size = vm->regs[REG_A0];
    vm->regs[REG_A0] = (long long)cccc_vm_heap_malloc(vm, requested_size);
    return 0;
}

// Backs the ALCA opcode: bare `__builtin_alloca` storage (see
// ALCA's own comment in ops.h for the full ALLOC_KIND_ALLOCA vs.
// ALLOC_KIND_FRAME split). A VLA's own storage goes through the sibling
// cccc_vm_heap_alloc_vla/ALCV below instead.
static void *cccc_vm_heap_alloca(VirtualMachine *vm, long long requested_size,
                                 size_t alignment) {
    if (alignment < VM_HEAP_MIN_ALIGN)
        alignment = VM_HEAP_MIN_ALIGN;
    void *user_ptr = vm_heap_alloc_ex(vm, requested_size, alignment,
                                           ALLOC_KIND_ALLOCA);
    if (vm->debug_vm && user_ptr) {
        printf("ALCA: allocated %zu bytes at 0x%llx\n",
               (size_t)((requested_size + 7) & ~7), (long long)user_ptr);
    }
    return user_ptr;
}

static inline int op_ALCA_fn(VirtualMachine *vm) {
    // bare alloca: size in REG_A0, return pointer in REG_A0
    long long requested_size = vm->regs[REG_A0];
    vm->regs[REG_A0] =
        (long long)cccc_vm_heap_alloca(vm, requested_size, VM_HEAP_MIN_ALIGN);
    return 0;
}

static inline int op_ALCAA_fn(VirtualMachine *vm) {
    long long requested_size = vm->regs[REG_A0];
    size_t    alignment      = (size_t)vm->regs[REG_A1] / 8;
    vm->regs[REG_A0] =
        (long long)cccc_vm_heap_alloca(vm, requested_size, alignment);
    return 0;
}

// Backs the ALCV opcode: VLA backing storage. Identical register/
// ABI shape to ALCA/MALC/ALCB (size=A0, result=A0) -- the only difference
// is ALLOC_KIND_FRAME instead of ALCA's ALLOC_KIND_
// ALLOCA. Split out from ALCA so block-exit reclamation (HREL) can
// sweep a VLA's storage -- which dies at the end of its declaring block --
// without ever touching a bare alloca's storage in the same block, which
// lives until the frame returns. See ALCV's own comment in ops.h.
void *cccc_vm_heap_alloc_vla(VirtualMachine *vm, long long requested_size) {
    void *user_ptr =
        vm_heap_alloc_ex(vm, requested_size, VM_HEAP_MIN_ALIGN,
                              ALLOC_KIND_FRAME);
    if (vm->debug_vm && user_ptr) {
        printf("ALCV: allocated %zu bytes at 0x%llx\n",
               (size_t)((requested_size + 7) & ~7), (long long)user_ptr);
    }
    return user_ptr;
}

static inline int op_ALCV_fn(VirtualMachine *vm) {
    // VLA storage: size in REG_A0, return pointer in REG_A0
    long long requested_size = vm->regs[REG_A0];
    vm->regs[REG_A0] = (long long)cccc_vm_heap_alloc_vla(vm, requested_size);
    return 0;
}

static inline int op_HMRK_fn(VirtualMachine *vm) {
    // Format: [HMRK] [depth:i32]
    int depth = (int)cc_read_word(vm);
    // A goto or switch can reach a declaration whose old copy is live.
    heap_marks_release(vm, depth);
    heap_marks_push(vm, vm->bp, depth);
    return 0;
}

static inline int op_HREL_fn(VirtualMachine *vm) {
    // Format: [HREL] [depth:i32]
    int depth = (int)cc_read_word(vm);
    heap_marks_release(vm, depth);
    return 0;
}

// Backs the ALCB opcode: __block variable heap boxes. Identical
// register/ABI shape to ALCA/MALC (size=A0, result=A0) -- the only
// difference is ALLOC_KIND_BLOCK_BOX. Split out from
// ALCA so reclamation can never sweep a __block box:
// Block_copy is expected to let one legitimately outlive its declaring
// frame, unlike alloca/VLA storage (ALLOC_KIND_FRAME), which dies with it.
void *cccc_vm_heap_alloc_block(VirtualMachine *vm, long long requested_size) {
    void *user_ptr =
        vm_heap_alloc_ex(vm, requested_size, VM_HEAP_MIN_ALIGN,
                              ALLOC_KIND_BLOCK_BOX);
    if (vm->debug_vm && user_ptr) {
        printf("ALCB: allocated %zu bytes at 0x%llx\n",
               (size_t)((requested_size + 7) & ~7), (long long)user_ptr);
    }
    return user_ptr;
}

static inline int op_ALCB_fn(VirtualMachine *vm) {
    // __block box: size in REG_A0, return pointer in REG_A0
    long long requested_size = vm->regs[REG_A0];
    vm->regs[REG_A0] = (long long)cccc_vm_heap_alloc_block(vm, requested_size);
    return 0;
}

// Shared by op_MALCA_fn (direct `aligned_alloc(...)` calls) and
// cccc_ffi_aligned_alloc (stdlib.c) -- see cccc_vm_heap_malloc above.
void *cccc_vm_heap_malloc_aligned(VirtualMachine *vm, long long requested_size,
                                  size_t alignment) {
    // aligned_alloc requires a power-of-two alignment; reject anything else.
    // A smaller one than malloc's is raised to it.
    if (alignment == 0 || (alignment & (alignment - 1)) != 0)
        return NULL;
    if (alignment < VM_HEAP_MIN_ALIGN)
        alignment = VM_HEAP_MIN_ALIGN;

    void *user_ptr = vm_heap_alloc(vm, requested_size, alignment);
    if (vm->debug_vm && user_ptr) {
        printf("MALCA: allocated %zu bytes aligned to %zu at 0x%llx\n",
               (size_t)requested_size, alignment, (long long)user_ptr);
    }
    return user_ptr;
}

static inline int op_MALCA_fn(VirtualMachine *vm) {
    // aligned_alloc: size in REG_A0, alignment in REG_A1, return pointer in
    // REG_A0
    long long requested_size = vm->regs[REG_A0];
    size_t    alignment      = (size_t)vm->regs[REG_A1];
    vm->regs[REG_A0] =
        (long long)cccc_vm_heap_malloc_aligned(vm, requested_size, alignment);
    return 0;
}

// True if `ptr` is inside the VM heap arena. Host-allocator pointers (e.g.
// from Block_copy, strdup, aligned_alloc) live outside [heap_seg, heap_end).
static inline int is_vm_heap_ptr(VirtualMachine *vm, void *ptr) {
    return (char *)ptr >= vm->heap_seg && (char *)ptr < vm->heap_end;
}

// Shared by op_MFRE_fn (direct `free(...)`/`free_sized(...)`/
// `free_aligned_sized(...)` calls) and cccc_ffi_free (stdlib.c) -- a
// bare `free` value escaping into a function pointer and called indirectly
// bypasses codegen's syntactic routing entirely. Returns 0 on success, -1 if
// a fatal heap-safety violation (double free, or a pointer that does not
// start a block) was detected and already reported via printf above --
// op_MFRE_fn propagates that through the opcode dispatch's normal
// VM_TRAP_OR_RETURN/auto-debug-on-crash path; cccc_ffi_free (which has no
// such path available several C frames deep in a native call) instead
// hard-exits via error() using the same already-printed diagnostic.
int cccc_vm_heap_free(VirtualMachine *vm, void *ptr) {
    if (!ptr) {
        return 0; // free(NULL) is a no-op
    }

    // Pointer isn't inside the VM heap arena at all -- it came from a host
    // allocator (e.g. Block_copy's malloc). Fall back to system free.
    if (!is_vm_heap_ptr(vm, ptr)) {
        if (vm->comptime_depth && !vm->comptime_hooks->host_ptr_take(vm, ptr))
            return cccc_comptime_fault(vm, "free", ptr, 1, true);
        cc_race_forget_host_block(vm, ptr);
        free(ptr);
        return 0;
    }

    HeapBlockInfo info;
    if (!heap_alloc_find(vm->heap_alloc, ptr, &info) || info.base != ptr ||
        info.freed || info.kind == ALLOC_KIND_FRAME ||
        info.kind == ALLOC_KIND_ALLOCA) {
        printf("\n========== DOUBLE FREE ==========\n");
        printf("Pointer already freed or not an allocation: 0x%llx\n",
               (long long)ptr);
        printf("===================================\n");
        return -1;
    }
    if (info.canary && heap_canary_corrupt(vm, &info))
        return -1;
    if ((vm->flags & CCCC_MEMORY_POISONING) && info.kind == ALLOC_KIND_USER)
        memset(info.base, 0xDD, info.requested);
    cc_safety_release(vm, &info);

    if (vm->debug_vm) {
        printf("MFRE: freed pointer 0x%llx\n", (long long)ptr);
    }
    return 0;
}

static inline int op_MFRE_fn(VirtualMachine *vm) {
    // free: pointer in REG_A0
    void *ptr = (void *)vm->regs[REG_A0];
    return cccc_vm_heap_free(vm, ptr);
}

static inline int op_MCPY_fn(VirtualMachine *vm) {
    // memcpy: dest in REG_A0, src in REG_A1, count in REG_A2
    void  *dest  = (void *)vm->regs[REG_A0];
    void  *src   = (void *)vm->regs[REG_A1];
    size_t count = (size_t)vm->regs[REG_A2];
    COMPTIME_CONTAIN_BLOCK(vm, src, count, false);
    COMPTIME_CONTAIN_BLOCK(vm, dest, count, true);
    race_access(vm, src, count, RACE_READ);
    race_access(vm, dest, count, RACE_WRITE);
    memmove(dest, src, count); // self-assignment passes dest == src
    return 0;
}

static inline int op_MSET_fn(VirtualMachine *vm) {
    // Zero-fill: dest in REG_A0, count in REG_A2 (REG_A1 unused, value is
    // always 0) Backs ND_MEMZERO (the pre-zero step emitted for partial
    // aggregate initialisers).
    void  *dest  = (void *)vm->regs[REG_A0];
    size_t count = (size_t)vm->regs[REG_A2];
    COMPTIME_CONTAIN_BLOCK(vm, dest, count, true);
    race_access(vm, dest, count, RACE_WRITE);
    memset(dest, 0, count);
    return 0;
}

// ========== Wide _BitInt(N>64) multi-word arithmetic/shifts ==========
// Thin dispatch into the existing runtime helpers in src/stdlib/wide_bitint.c
// (still used directly by the FFI/CALLF path for AND/OR/XOR/CMP/casts) —
// bypasses CALLF argument marshalling for the 8 hot ops in. Declared in
// internal.h (shared with parse_analysis.c's compile-time wide-const folder,
//).

// Comptime operand checks for the wide-bitint ops, whose operand
// sizes ride in registers.
static int comptime_wide_check(VirtualMachine *vm, bool b_is_ptr) {
    long long words = vm->regs[REG_A3];
    if (words <= 0 || words > (1 << 16))
        return cccc_comptime_fault(vm, "wide integer", (void *)vm->regs[REG_A0],
                                   0, true);
    size_t n = (size_t)words * sizeof(uint64_t);
    if (!cccc_comptime_addr_ok(vm, (void *)vm->regs[REG_A0], n, true))
        return cccc_comptime_fault(vm, "wide integer", (void *)vm->regs[REG_A0],
                                   n, true);
    if (!cccc_comptime_addr_ok(vm, (void *)vm->regs[REG_A1], n, false))
        return cccc_comptime_fault(vm, "wide integer", (void *)vm->regs[REG_A1],
                                   n, false);
    if (b_is_ptr &&
        !cccc_comptime_addr_ok(vm, (void *)vm->regs[REG_A2], n, false))
        return cccc_comptime_fault(vm, "wide integer", (void *)vm->regs[REG_A2],
                                   n, false);
    return 0;
}

#define COMPTIME_WIDE(vm, b_is_ptr)                                            \
    do {                                                                       \
        if (__builtin_expect((vm)->comptime_depth != 0, 0) &&                  \
            comptime_wide_check((vm), (b_is_ptr)))                             \
            return -1;                                                         \
    } while (0)

static inline int op_WIDE_ADD_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, true);
    __cccc_bitint_add((uint64_t *)vm->regs[REG_A0],
                      (uint64_t *)vm->regs[REG_A1],
                      (uint64_t *)vm->regs[REG_A2], (int)vm->regs[REG_A3],
                      (int)vm->regs[REG_A4]);
    return 0;
}

static inline int op_WIDE_SUB_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, true);
    __cccc_bitint_sub((uint64_t *)vm->regs[REG_A0],
                      (uint64_t *)vm->regs[REG_A1],
                      (uint64_t *)vm->regs[REG_A2], (int)vm->regs[REG_A3],
                      (int)vm->regs[REG_A4]);
    return 0;
}

static inline int op_WIDE_MUL_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, true);
    __cccc_bitint_mul((uint64_t *)vm->regs[REG_A0],
                      (uint64_t *)vm->regs[REG_A1],
                      (uint64_t *)vm->regs[REG_A2], (int)vm->regs[REG_A3],
                      (int)vm->regs[REG_A4]);
    return 0;
}

static inline int op_WIDE_DIV_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, true);
    uint64_t       *dst   = (uint64_t *)vm->regs[REG_A0];
    const uint64_t *a     = (const uint64_t *)vm->regs[REG_A1];
    const uint64_t *b     = (const uint64_t *)vm->regs[REG_A2];
    int             words = (int)vm->regs[REG_A3];
    int             width = (int)vm->regs[REG_A4];
    if (vm->regs[REG_A5])
        __cccc_bitint_sdiv(dst, a, b, words, width);
    else
        __cccc_bitint_udiv(dst, a, b, words, width);
    return 0;
}

static inline int op_WIDE_MOD_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, true);
    uint64_t       *dst   = (uint64_t *)vm->regs[REG_A0];
    const uint64_t *a     = (const uint64_t *)vm->regs[REG_A1];
    const uint64_t *b     = (const uint64_t *)vm->regs[REG_A2];
    int             words = (int)vm->regs[REG_A3];
    int             width = (int)vm->regs[REG_A4];
    if (vm->regs[REG_A5])
        __cccc_bitint_smod(dst, a, b, words, width);
    else
        __cccc_bitint_umod(dst, a, b, words, width);
    return 0;
}

static inline int op_WIDE_SHL_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, false);
    __cccc_bitint_shl((uint64_t *)vm->regs[REG_A0],
                      (uint64_t *)vm->regs[REG_A1], vm->regs[REG_A2],
                      (int)vm->regs[REG_A3], (int)vm->regs[REG_A4]);
    return 0;
}

static inline int op_WIDE_SHR_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, false);
    __cccc_bitint_sshr((uint64_t *)vm->regs[REG_A0],
                       (uint64_t *)vm->regs[REG_A1], vm->regs[REG_A2],
                       (int)vm->regs[REG_A3], (int)vm->regs[REG_A4]);
    return 0;
}

static inline int op_WIDE_USHR_fn(VirtualMachine *vm) {
    COMPTIME_WIDE(vm, false);
    __cccc_bitint_ushr((uint64_t *)vm->regs[REG_A0],
                       (uint64_t *)vm->regs[REG_A1], vm->regs[REG_A2],
                       (int)vm->regs[REG_A3], (int)vm->regs[REG_A4]);
    return 0;
}

// Resizes the VM heap block at `ptr` to `new_size` bytes in place when the
// block has room, else moves it. Returns the block, or NULL with the old block
// kept when allocation fails. A pointer that does not start a live block is
// reported like a bad `free` and sets *invalid.
static void *vm_heap_realloc_block(VirtualMachine *vm, void *ptr,
                                   long long new_size, bool *invalid) {
    HeapBlockInfo old;
    if (!heap_alloc_find(vm->heap_alloc, ptr, &old) || old.base != ptr ||
        old.freed || old.kind == ALLOC_KIND_FRAME ||
        old.kind == ALLOC_KIND_ALLOCA) {
        *invalid = cccc_vm_heap_free(vm, ptr) != 0;
        return NULL;
    }
    if (old.canary && heap_canary_corrupt(vm, &old)) {
        *invalid = true;
        return NULL;
    }
    bool grows = (size_t)new_size > old.requested;
    if (grows)
        cc_race_forget(vm, (char *)ptr + old.requested,
                       (size_t)new_size - old.requested);
    if (old.canary) {
        if (heap_alloc_resize(vm->heap_alloc, ptr,
                              (size_t)new_size + CANARY_BYTES)) {
            heap_canary_arm(vm, ptr, (size_t)new_size);
            if (grows && (vm->flags & CCCC_MEMORY_POISONING))
                memset((char *)ptr + old.requested, 0xCD,
                       (size_t)new_size - old.requested);
            return ptr;
        }
    } else if (heap_alloc_resize(vm->heap_alloc, ptr, (size_t)new_size)) {
        if (grows && (vm->flags & CCCC_MEMORY_POISONING))
            memset((char *)ptr + old.requested, 0xCD,
                   (size_t)new_size - old.requested);
        return ptr;
    }
    void *new_ptr = vm_heap_alloc(vm, new_size, VM_HEAP_MIN_ALIGN);
    if (!new_ptr)
        return NULL;
    memcpy(new_ptr, ptr,
           old.requested < (size_t)new_size ? old.requested : (size_t)new_size);
    if (vm->flags & CCCC_MEMORY_POISONING)
        memset(ptr, 0xDD, old.requested);
    if (vm->flags & CCCC_TYPE_CHECKS)
        cc_safety_shadow_copy(vm, new_ptr, ptr,
                              old.requested < (size_t)new_size
                                  ? old.requested
                                  : (size_t)new_size);
    cc_safety_release(vm, &old);
    return new_ptr;
}

static inline int op_REALC_fn(VirtualMachine *vm) {
    // realloc: ptr in REG_A0, new_size in REG_A1, return in REG_A0
    void     *ptr      = (void *)vm->regs[REG_A0];
    long long new_size = vm->regs[REG_A1];

    if (!ptr) {
        // realloc(NULL, size) == malloc(size)
        vm->regs[REG_A0] = new_size;
        return op_MALC_fn(vm);
    }

    if (new_size <= 0) {
        // realloc(ptr, 0) == free(ptr)
        op_MFRE_fn(vm);
        vm->regs[REG_A0] = 0;
        return 0;
    }

    // Pointer isn't inside the VM heap arena at all (e.g. Block_copy's
    // malloc): fall back to system realloc directly.
    if (!is_vm_heap_ptr(vm, ptr)) {
        if (vm->comptime_depth && !vm->comptime_hooks->host_ptr_take(vm, ptr))
            return cccc_comptime_fault(vm, "realloc", ptr, 1, true);
        void *new_ptr    = realloc(ptr, (size_t)new_size);
        vm->regs[REG_A0] = (long long)new_ptr;
        if (vm->comptime_depth)
            vm->comptime_hooks->host_ptr_add(vm, new_ptr);
        return 0;
    }

    bool  invalid = false;
    void *new_ptr = vm_heap_realloc_block(vm, ptr, new_size, &invalid);
    if (invalid)
        return -1;
    vm->regs[REG_A0] = (long long)new_ptr;
    return 0;
}

static inline int op_CALC_fn(VirtualMachine *vm) {
    // calloc: nmemb in REG_A0, size in REG_A1, return in REG_A0
    vm->regs[REG_A0] = (long long)cccc_vm_heap_calloc(vm, vm->regs[REG_A0],
                                                      vm->regs[REG_A1]);
    return 0;
}

// cccc_ffi_calloc/realloc (stdlib.c) back a bare
// calloc/realloc value escaping into a function pointer and
// called indirectly -- unlike op_CALC_fn/op_REALC_fn above,
// these are NOT register-based opcode glue but fresh, small orchestrations
// built from the same shared primitives (cccc_vm_heap_malloc/
// cccc_vm_heap_free), so the opcode functions above are untouched and their
// direct-call behavior carries zero risk from this addition.
void *cccc_vm_heap_calloc(VirtualMachine *vm, long long nmemb, long long size) {
    size_t total;
    if (nmemb < 0 || size < 0 ||
        __builtin_mul_overflow((size_t)nmemb, (size_t)size, &total) ||
        total > (size_t)INT64_MAX) {
        errno = ENOMEM;
        return NULL;
    }
    void *ptr = cccc_vm_heap_malloc(vm, (long long)total);
    if (ptr)
        memset(ptr, 0, total);
    return ptr;
}

void *cccc_vm_heap_realloc(VirtualMachine *vm, void *ptr, long long new_size) {
    if (!ptr)
        return cccc_vm_heap_malloc(
            vm, new_size); // realloc(NULL, size) == malloc(size)

    if (new_size <= 0) {
        // realloc(ptr, 0) == free(ptr); a fatal free-path violation here is
        // already reported by cccc_vm_heap_free's own diagnostic printf --
        // nothing further to add before returning NULL.
        cccc_vm_heap_free(vm, ptr);
        return NULL;
    }

    // Pointer isn't inside the VM heap arena (e.g. Block_copy's malloc,
    // strdup, aligned_alloc under -V) -- fall back to system realloc
    // directly, same fallback op_REALC_fn applies.
    if (!is_vm_heap_ptr(vm, ptr))
        return realloc(ptr, (size_t)new_size);
    bool invalid = false;
    return vm_heap_realloc_block(vm, ptr, new_size, &invalid);
}

// ========== Dynamic Object Size Opcode ==========

static inline int op_DYNOBJSZ_fn(VirtualMachine *vm) {
    // Runtime object byte-size: rd = remaining bytes in the heap allocation
    // containing regs[rs] (base or interior pointer).
    // Format: [DYNOBJSZ] [rd:8|rs:8|unused:48] [type:i64]
    //
    // Mirrors __builtin_object_size semantics at runtime:
    //   type bit 1 == 0 → max fallback (size_t)-1 on unknown (type 0 or 1)
    //   type bit 1 == 1 → min fallback 0 on unknown (type 2 or 3)
    //
    // Looks up the containing allocation in the heap allocator, then computes
    // requested_size - (ptr - base). This handles both base pointers
    // (offset 0) and interior pointers (p + k) uniformly. Non-heap, freed,
    // and out-of-range pointers (offset > requested_size, e.g. into the
    // alignment padding past the requested bytes) fall through to the
    // conservative fallback.
    //
    // alloca()/VLA buffers need no separate handling here: they are VM heap
    // blocks like any other.
    //
    // With DYNOBJSZ_SUBOBJECT, imm >> 8 is the size of the member ptr points
    // into and regs[roff] the byte offset into it; the answer is capped at
    // what is left of the member, and an unknown object gives that remainder.
    long long operands = cc_read_word(vm);
    int       rd, rs, roff, unused;
    DECODE_RRRS(operands, rd, rs, roff, unused);
    (void)unused;
    long long type = cc_read_i64(vm);
    bool      sub  = type & DYNOBJSZ_SUBOBJECT;

    long long ptr  = vm->regs[rs];

    // Conservative fallback depends on the type argument (bit 1).
    size_t result = (type & 2) && !sub ? 0 : (size_t)-1;

    // Only VM heap pointers have a tracked allocation.
    if (ptr != 0 && ptr >= (long long)vm->heap_seg &&
        ptr < (long long)vm->heap_end) {
        HeapBlockInfo info;
        if (heap_alloc_find(vm->heap_alloc, (void *)ptr, &info)) {
            size_t offset = (size_t)((char *)ptr - info.base);
            if (offset <= info.requested)
                result = info.requested - offset;
        }
    }

    if (sub) {
        uint64_t sub_size = (uint64_t)type >> 8;
        uint64_t off      = (uint64_t)vm->regs[roff];
        uint64_t sub_rem  = off <= sub_size ? sub_size - off : 0;
        if (sub_rem < result)
            result = sub_rem;
    }

    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)(size_t)result;
    return 0;
}

// ========== Pointer checks ==========
//
// The VM heap block holding `ptr` (a base or interior pointer), with `ptr`'s
// offset into it. False for an address outside the VM heap or one that starts
// no live block. A block's bound is the bytes the allocation asked for.
static bool heap_block_for_ptr(VirtualMachine *vm, long long ptr,
                               HeapBlockInfo *b, size_t *off) {
    if (ptr < (long long)vm->heap_seg || ptr >= (long long)vm->heap_end)
        return false;
    if (!heap_alloc_find(vm->heap_alloc, (void *)ptr, b))
        return false;
    *off = (size_t)(ptr - (long long)b->base);
    return true;
}

static inline int op_CHKP3_fn(VirtualMachine *vm) {
    // Format: [CHKP3] [rs:8|unused:56]
    long long operands = cc_read_word(vm);
    int       rs;
    DECODE_R(operands, rs);
    long long ptr = vm->regs[rs];

    if (!(vm->flags & CCCC_POINTER_CHECKS))
        return 0;

    if (ptr == 0) {
        printf("\n========== NULL POINTER DEREFERENCE ==========\n");
        printf("Attempted to dereference NULL pointer\n");
        printf("PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("============================================\n");
        return -1;
    }
    if (vm->flags & CCCC_DANGLING_DETECT) {
        int r = cc_safety_chkp3_dangling(vm, ptr);
        if (r)
            return r;
    }
    if (vm->flags & (CCCC_UAF_DETECTION | CCCC_MEMORY_TAGGING))
        return cc_safety_chkp3_heap(vm, ptr);
    return 0;
}

static inline int op_CHKA3_fn(VirtualMachine *vm) {
    // Format: [CHKA3] [rs:8|unused:56] [alignment:64]
    long long operands = cc_read_word(vm);
    int       rs;
    DECODE_R(operands, rs);
    size_t    alignment = (size_t)cc_read_i64(vm);
    long long ptr       = vm->regs[rs];

    if (!(vm->flags & CCCC_ALIGNMENT_CHECKS))
        return 0;
    if (ptr == 0)
        return 0; // CHKP3 reports NULL

    if (alignment > 1 && ((unsigned long long)ptr % alignment) != 0) {
        printf("\n========== ALIGNMENT ERROR ==========\n");
        printf("Pointer is misaligned for type\n");
        printf("Address:       0x%llx\n", ptr);
        printf("Required alignment: %zu bytes\n", alignment);
        printf("Current PC:    0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("=====================================\n");
        return -1;
    }
    return 0;
}

// CHKB (`p + n`, and so `a[i]`) and CHKBN (`p - n`): the offset is added to or
// subtracted from p's offset into its block. This is the pointer-formation half
// of the bounds check: a result exactly one past the block's end is legal C to
// form, so only a result before the start or past that end is an error. CHKD
// is the dereference half.
static inline int chkb_common(VirtualMachine *vm, int rs1, int rs2,
                              bool is_sub) {
    if (!(vm->flags & CCCC_BOUNDS_CHECKS))
        return 0;

    long long base          = vm->regs[rs1];
    long long scaled_offset = vm->regs[rs2];

    // The bound is checked against the offset from the block's own start, so a
    // negative offset is only an error when it steps before the block (`p =
    // q + 2; p[-1]` is valid, `p[-3]` is not).
    HeapBlockInfo b;
    size_t        base_off;
    if (heap_block_for_ptr(vm, base, &b, &base_off)) {
        long long eff = is_sub ? (long long)base_off - scaled_offset
                               : (long long)base_off + scaled_offset;
        if (eff < 0 || eff > (long long)b.requested) {
            printf("\n========== ARRAY BOUNDS ERROR ==========\n");
            printf("Array index out of bounds\n");
            printf("Scaled offset: %lld bytes (base offset %zu)\n",
                   scaled_offset, base_off);
            printf("Array size:    %zu bytes\n", b.requested);
            printf("Base address:  0x%llx\n", base);
            printf("Allocated at PC offset: %lld\n", b.pc);
            printf("PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
                   (long long)vm->pc);
            printf("=========================================\n");
            return -1;
        }
    }
    // A base outside the VM heap has no known bound here: a subscript over a
    // fixed-size array is checked statically by CHKBS, and a negative offset
    // from an arbitrary interior pointer is legal (`p--`).
    return 0;
}

static inline int op_CHKB_fn(VirtualMachine *vm) {
    // Format: [CHKB] [rs1:base, rs2:scaled_offset]
    long long operands = cc_read_word(vm);
    int       rs1, rs2;
    DECODE_RR(operands, rs1, rs2);
    return chkb_common(vm, rs1, rs2, false);
}

static inline int op_CHKBN_fn(VirtualMachine *vm) {
    // Format: [CHKBN] [rs1:base, rs2:scaled_offset]
    long long operands = cc_read_word(vm);
    int       rs1, rs2;
    DECODE_RR(operands, rs1, rs2);
    return chkb_common(vm, rs1, rs2, true);
}

// The dereference half of the bounds check: traps when the access_size bytes at
// regs[rs_addr] run past the block's end. Silent for NULL (CHKP3's job) and for
// an address that is not in a live VM heap block, which has no bound to check.
static inline int op_CHKD_fn(VirtualMachine *vm) {
    // Format: [CHKD] [rs_addr:8|unused:8] [access_size:i64]
    long long operands = cc_read_word(vm);
    int       rs_addr, unused;
    DECODE_RR(operands, rs_addr, unused);
    (void)unused;
    long long access_size = cc_read_i64(vm);

    if (!(vm->flags & CCCC_BOUNDS_CHECKS))
        return 0;

    long long ptr = vm->regs[rs_addr];
    if (ptr == 0)
        return 0;

    HeapBlockInfo b;
    size_t        base_off;
    if (!heap_block_for_ptr(vm, ptr, &b, &base_off))
        return 0;

    if ((long long)base_off + access_size > (long long)b.requested) {
        printf("\n========== ARRAY BOUNDS ERROR ==========\n");
        printf("Dereference out of bounds\n");
        printf("Access offset: %zu bytes (accessing %lld bytes)\n", base_off,
               access_size);
        printf("Array size:    %zu bytes\n", b.requested);
        printf("Base address:  0x%llx\n", ptr);
        printf("Allocated at PC offset: %lld\n", b.pc);
        printf("PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("=========================================\n");
        return -1;
    }
    return 0;
}

// A scaled offset into a fixed-size array whose byte limit is known at compile
// time, which CHKB cannot resolve for stack or global storage.
static inline int op_CHKBS_fn(VirtualMachine *vm) {
    // Format: [CHKBS] [rs_off:8|unused:8] [limit:i64]
    long long operands = cc_read_word(vm);
    int       rs_off, unused;
    DECODE_RR(operands, rs_off, unused);
    (void)unused;
    long long limit = cc_read_i64(vm);

    if (!(vm->flags & CCCC_BOUNDS_CHECKS))
        return 0;

    long long off = vm->regs[rs_off];
    if (off < 0 || off > limit) {
        printf("\n========== ARRAY BOUNDS ERROR ==========\n");
        printf("Array index out of bounds\n");
        printf("Scaled offset: %lld bytes\n", off);
        printf("Largest valid offset: %lld bytes\n", limit);
        printf("PC: 0x%llx (offset: %lld)\n", (long long)vm->pc,
               (long long)vm->pc);
        printf("=========================================\n");
        return -1;
    }
    return 0;
}

// Pointer arithmetic against a recorded object (MARKP): `base +/- off` must
// stay within [object base, object end], one past the end included. Only the
// pointer `&obj` produced is recorded, so only arithmetic on it is checked: a
// result carries no record. A record ends with the frame that owns the object.
static inline int op_CHKPA_fn(VirtualMachine *vm) {
    // Format: [CHKPA] [rs1:base, rs2:scaled_offset | CHKPA_SUB]
    long long operands = cc_read_word(vm);
    int       rs1, rs2;
    DECODE_RR(operands, rs1, rs2);
    bool is_sub = (operands & CHKPA_SUB) != 0;

    if (!(vm->flags & CCCC_INVALID_ARITH) ||
        !(vm->flags & CCCC_PROVENANCE_TRACK))
        return 0;

    long long from = vm->regs[rs1];
    if (from == 0)
        return 0;
    long long ptr = is_sub ? from - vm->regs[rs2] : from + vm->regs[rs2];

    ProvenanceInfo *info =
        (ProvenanceInfo *)hashmap_get_int(&vm->provenance, from);
    if (info && cc_safety_epoch_live(vm, from, info->epoch)) {
        long long end = info->base + (long long)info->size;
        if ((ptr < info->base && !info->shared_base) || ptr > end) {
            const char *origins[] = {"HEAP", "STACK", "GLOBAL"};
            printf("\n========== INVALID POINTER ARITHMETIC ==========\n");
            printf("Pointer arithmetic result outside object bounds\n");
            printf("Origin:      %s\n", origins[info->origin_type]);
            printf("Object base: 0x%llx\n", info->base);
            printf("Object size: %zu bytes\n", info->size);
            printf("Result ptr:  0x%llx\n", ptr);
            printf("Offset:      %lld bytes from base\n", ptr - info->base);
            printf("PC:          0x%llx (offset: %lld)\n", (long long)vm->pc,
                   (long long)vm->pc);
            printf("===============================================\n");
            return -1;
        }
    }
    return 0;
}

static inline int op_MARKP_fn(VirtualMachine *vm) {
    // Format: [MARKP] [rs_ptr:8 | rs_base:8] [origin_type | MARKP_SHARED_BASE]
    //         [size:i64]
    long long operands = cc_read_word(vm);
    int       rs_ptr, rs_base;
    DECODE_RR(operands, rs_ptr, rs_base);
    long long origin   = cc_read_word(vm);
    size_t size        = (size_t)cc_read_i64(vm);

    if (!(vm->flags & CCCC_PROVENANCE_TRACK))
        return 0;

    long long       ptr  = vm->regs[rs_ptr];
    long long       base = vm->regs[rs_base];

    ProvenanceInfo *info = hashmap_get_int(&vm->provenance, ptr);
    if (!info)
        info = malloc(sizeof(ProvenanceInfo));
    if (!info)
        return 0;
    info->origin_type = (int)(origin & ~MARKP_SHARED_BASE);
    info->shared_base = (origin & MARKP_SHARED_BASE) != 0;
    info->epoch       = cc_safety_frame_epoch(vm);
    info->base        = base;
    info->size        = size;
    hashmap_put_int(&vm->provenance, ptr, info);
    return 0;
}

static inline int op_HOLE_fn(VirtualMachine *vm) {
    printf("\nError: executed reclaimed code at PC %lld\n",
           (long long)vm->pc - 1);
    return -1;
}

// ========== Setjmp/Longjmp ==========

// A longjmp target must be a live-looking frame: pc inside the text emitted so
// far, sp/bp inside the VM stack.
static bool comptime_jmp_buf_ok(VirtualMachine *vm, const long long *jb) {
    size_t stack_len = vm->stack_committed;
    return (unsigned long long)jb[0] < vm->text_ptr &&
           comptime_addr_in((void *)jb[1], 1, vm->stack_base, stack_len) &&
           comptime_addr_in((void *)jb[2], 1, vm->stack_base, stack_len);
}

// jmp_buf slots past the frame: the callee-saved registers a promoted local may
// live in. longjmp skips the LEV3 of every frame it discards, so those frames
// never restore them.
enum { JMP_SAVED_REGS = 4, JMP_SAVED_FREGS = 12, JMP_SLOTS = 16 };

static inline int op_SETJMP_fn(VirtualMachine *vm) {
    COMPTIME_CONTAIN(vm, vm->regs[REG_A0], JMP_SLOTS * sizeof(long long), true);
    // setjmp: jmp_buf address in REG_A0, return 0 in REG_A0
    long long *jmp_buf = (long long *)vm->regs[REG_A0];
    jmp_buf[0]         = (long long)vm->pc;
    jmp_buf[1]         = (long long)vm->sp;
    jmp_buf[2]         = (long long)vm->bp;
    jmp_buf[3]         = -1; // reserved
    for (int i = 0; i < 8; i++)
        jmp_buf[JMP_SAVED_REGS + i] = vm->regs[REG_S0 + i];
    for (int i = 0; i < 4; i++)
        memcpy(&jmp_buf[JMP_SAVED_FREGS + i], &vm->fregs[FREG_S0 + i].f64,
               sizeof(long long));
    vm->regs[REG_A0] = 0; // setjmp returns 0 on direct call
    return 0;
}

static inline int op_LONGJMP_fn(VirtualMachine *vm) {
    COMPTIME_CONTAIN(vm, vm->regs[REG_A0], JMP_SLOTS * sizeof(long long),
                     false);
    if (vm->comptime_depth &&
        !comptime_jmp_buf_ok(vm, (long long *)vm->regs[REG_A0]))
        return cccc_comptime_abort(vm, "longjmp target is not a live frame");
    // longjmp: jmp_buf address in REG_A0, value in REG_A1
    long long *jmp_buf = (long long *)vm->regs[REG_A0];
    long long  val     = vm->regs[REG_A1];
    vm->pc             = (Pc)jmp_buf[0];
    vm->sp             = (long long *)jmp_buf[1];
    vm->bp             = (long long *)jmp_buf[2];
    for (int i = 0; i < 8; i++)
        vm->regs[REG_S0 + i] = jmp_buf[JMP_SAVED_REGS + i];
    for (int i = 0; i < 4; i++)
        memcpy(&vm->fregs[FREG_S0 + i].f64, &jmp_buf[JMP_SAVED_FREGS + i],
               sizeof(long long));

    // longjmp can unwind several frames at once: reclaim every discarded
    // frame's alloca/VLA storage -- those frames never ran their own LEV3, so
    // nothing else would free it.
    vm_unwind_frames(vm, vm->bp);

    vm->regs[REG_A0] = val ? val : 1; // Return value (never 0)

    // The target may be outside the guest callback this ran in (a qsort
    // comparator, an obstack handler): leave it as C's longjmp would.
    if (cccc_callback_longjmp_leave(vm, vm->bp) < 0) {
        fprintf(stderr, "error: longjmp out of a callback with no enclosing "
                        "guest frame\n");
        return -1;
    }
    return 0;
}

static inline int op_DLOPEN_fn(VirtualMachine *vm) {
    const char *path = (const char *)vm->regs[REG_A0];
    int         mode = (int)vm->regs[REG_A1];
    vm->regs[REG_A0] = cccc_rt_dlopen(vm, path, mode);
    return 0;
}

static inline int op_DLSYM_fn(VirtualMachine *vm) {
    long long   handle = vm->regs[REG_A0];
    const char *symbol = (const char *)vm->regs[REG_A1];
    vm->regs[REG_A0]   = cccc_rt_dlsym(vm, handle, symbol);
    return 0;
}

static inline int op_DLCLOSE_fn(VirtualMachine *vm) {
    vm->regs[REG_A0] = cccc_rt_dlclose(vm, vm->regs[REG_A0]);
    return 0;
}

static inline int op_DLERROR_fn(VirtualMachine *vm) {
    vm->regs[REG_A0] = cccc_rt_dlerror(vm);
    return 0;
}

// ========== FFI ==========

static _Thread_local VirtualMachine *cccc_tls_ffi_vm;

VirtualMachine *cccc_current_ffi_vm(void) {
    return cccc_tls_ffi_vm;
}

// A longjmp out of a host call skips the restore at the end of
// cccc_call_native_function.
void cccc_ffi_vm_reset(void) {
    cccc_tls_ffi_vm = NULL;
}

void cccc_ffi_vm_set(VirtualMachine *vm) {
    cccc_tls_ffi_vm = vm;
}

int cccc_ffi_name_in_list(char **list, int count, const char *name) {
    if (!name)
        name = "<anonymous>";
    size_t len = strlen(name);
    for (int i = 0; i < count; i++) {
        if (strlen(list[i]) == len && memcmp(list[i], name, len) == 0)
            return 1;
    }
    return 0;
}

static int cccc_handle_ffi_policy_error(VirtualMachine *vm, const char *kind,
                                        const char *name, const char *details) {
    if (!name)
        name = "<anonymous>";
    printf("\n========== FFI SAFETY ERROR ==========\n");
    printf("Error type: %s\n", kind);
    printf("Function:   %s\n", name);
    printf("Details:    %s\n", details);
    printf("PC offset:  %u\n", (unsigned)vm->pc);
    printf("======================================\n");
    vm->regs[REG_A0] = 0;
    cccc_freg_set_f64(vm, FREG_A0, 0.0);
    return vm->ffi_errors_fatal ? -1 : 0;
}

// -fno-ffi / --ffi-allow / --ffi-deny verdict for `name`: 1 to proceed,
// otherwise cccc_handle_ffi_policy_error's result.
static int cccc_check_ffi_name_policy(VirtualMachine *vm, const char *name) {
    if (vm->disable_all_ffi)
        return cccc_handle_ffi_policy_error(
            vm, "FFI Disabled", name,
            "All FFI calls are disabled via -fno-ffi");

    if (vm->ffi_allow_count > 0 &&
        !cccc_ffi_name_in_list(vm->ffi_allow_list, vm->ffi_allow_count, name))
        return cccc_handle_ffi_policy_error(vm, "FFI Access Denied", name,
                                            "Function not in allow list");

    if (vm->ffi_allow_count == 0 &&
        cccc_ffi_name_in_list(vm->ffi_deny_list, vm->ffi_deny_count, name))
        return cccc_handle_ffi_policy_error(vm, "FFI Access Denied", name,
                                            "Function in deny list");
    return 1;
}

typedef enum {
    FFI_CALLEE_PLAIN,
    FFI_CALLEE_BUILD_API, // cccc build's builder API, outside the FFI policy
    FFI_CALLEE_BUILTIN,   // a comptime builtin: only the comptime policy
    FFI_CALLEE_FPCLASS,   // behind __builtin_isnan and friends: reads its arg
} FfiCalleeKind;

static FfiCalleeKind ffi_callee_kind(VirtualMachine *vm, const void *func_ptr,
                                     const char *name, FfiVerdict *verdict) {
    if (verdict && verdict->for_ptr == func_ptr)
        return verdict->kind;
    FfiCalleeKind kind = FFI_CALLEE_PLAIN;
    if (name && vm->comptime_hooks && vm->comptime_hooks->is_host_api &&
        vm->comptime_hooks->is_host_api(name))
        kind = FFI_CALLEE_BUILD_API;
    else if (vm->comptime_hooks && vm->comptime_hooks->is_builtin(func_ptr))
        kind = FFI_CALLEE_BUILTIN;
    else if (cc_is_fpclass_function(name))
        kind = FFI_CALLEE_FPCLASS;
    if (verdict)
        *verdict = (FfiVerdict){.for_ptr = func_ptr, .kind = kind};
    return kind;
}

static int cccc_check_ffi_policy(VirtualMachine *vm, FfiCalleeKind kind,
                                 const void *func_ptr,
                                 const char *name, int actual_nargs,
                                 int is_variadic, int num_fixed_args) {
    if (kind == FFI_CALLEE_BUILD_API)
        return 1;
    if (kind == FFI_CALLEE_PLAIN &&
        (vm->disable_all_ffi || vm->ffi_allow_count || vm->ffi_deny_count)) {
        int policy = cccc_check_ffi_name_policy(vm, name);
        if (policy != 1)
            return policy;
    }
    if (__builtin_expect(vm->comptime_depth != 0, 0))
        vm->comptime_hooks->enforce(vm, func_ptr, name);
    if (kind == FFI_CALLEE_BUILTIN)
        return 1;

    if (vm->enable_ffi_type_checking) {
        if (is_variadic) {
            if (actual_nargs < num_fixed_args) {
                printf("error: FFI function '%s': argument count mismatch "
                       "(requires at least %d, called with %d)\n",
                       name ? name : "<anonymous>", num_fixed_args,
                       actual_nargs);
                return -1;
            }
        } else if (actual_nargs != num_fixed_args) {
            printf("error: FFI function '%s': argument count mismatch "
                   "(requires %d, called with %d)\n",
                   name ? name : "<anonymous>", num_fixed_args, actual_nargs);
            return -1;
        }
    }

    return 1;
}

// Address of a registered host data object (an undefined extern global).
// The FFI flags and the comptime policy apply as to a call of the same name.
static inline int op_LDHA3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long idx  = cc_read_i64(vm);
    HostData *hd   = &vm->compiler.cdata_table[idx];
    void     *addr = hd->addr;
    if (__builtin_expect(vm->comptime_depth != 0 || vm->disable_all_ffi ||
                             vm->ffi_allow_count > 0 || vm->ffi_deny_count > 0,
                         0)) {
        if (cccc_check_ffi_name_policy(vm, hd->name) != 1)
            return -1;
        if (vm->comptime_depth != 0) {
            vm->comptime_hooks->enforce(vm, NULL, hd->name);
            if (!addr)
                return cccc_handle_ffi_policy_error(
                    vm, "Unresolved Symbol", hd->name,
                    "library symbols load after compile-time evaluation");
            addr = vm->comptime_hooks->host_data(vm, hd->name, addr, hd->size);
        }
    }
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)addr;
    return 0;
}

// ========== Fused indexed load/store ==========
// Effective address is (char *)regs[base] + regs[index] * scale + byte offset.
// Format: [op] [rd:8|base:8|index:8|scale:8] [offset:64]. Each handler checks
// exactly what its plain LDR_*/STR_* counterpart does.

static inline char *op_index_addr(VirtualMachine *vm, int base, int index,
                                  int scale, long long offset) {
    return (char *)vm->regs[base] + vm->regs[index] * (long long)scale + offset;
}

#define DEFINE_INDEX_LOAD(NAME, SIZE, LOAD)                                    \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, base, index, scale;                                      \
        DECODE_RRRS(operands, rd, base, index, scale);                         \
        char *addr = op_index_addr(vm, base, index, scale, cc_read_i64(vm));   \
        race_access(vm, addr, SIZE, RACE_READ);                                \
        WATCHPOINT_CHECK(vm, addr, SIZE, WATCH_READ);                          \
        if (rd != REG_ZERO) {                                                  \
            COMPTIME_CONTAIN(vm, addr, SIZE, false);                           \
            vm->regs[rd] = LOAD(addr);                                         \
        }                                                                      \
        return 0;                                                              \
    }

#define DEFINE_INDEX_STORE(NAME, SIZE, STORE)                                  \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, base, index, scale;                                      \
        DECODE_RRRS(operands, rd, base, index, scale);                         \
        char *addr = op_index_addr(vm, base, index, scale, cc_read_i64(vm));   \
        COMPTIME_CONTAIN(vm, addr, SIZE, true);                                \
        race_access(vm, addr, SIZE, RACE_WRITE);                               \
        STORE(addr, vm->regs[rd]);                                             \
        WATCHPOINT_CHECK(vm, addr, SIZE, WATCH_WRITE);                         \
        return 0;                                                              \
    }

#define LD_INDEX_I8(p)    (*(signed char *)(p))
#define ST_INDEX_I8(p, v) (*(char *)(p) = (char)(v))

DEFINE_INDEX_LOAD(LDR_INDEX_B, 1, LD_INDEX_I8)
DEFINE_INDEX_LOAD(LDR_INDEX_H, 2, ld_i16)
DEFINE_INDEX_LOAD(LDR_INDEX_W, 4, ld_i32)
DEFINE_INDEX_LOAD(LDR_INDEX_D, 8, ld_i64)
DEFINE_INDEX_LOAD(LDR_INDEX_UB, 1, ld_u8)
DEFINE_INDEX_LOAD(LDR_INDEX_UW, 4, ld_u32)
DEFINE_INDEX_STORE(STR_INDEX_B, 1, ST_INDEX_I8)
DEFINE_INDEX_STORE(STR_INDEX_H, 2, st_i16)
DEFINE_INDEX_STORE(STR_INDEX_W, 4, st_i32)
DEFINE_INDEX_STORE(STR_INDEX_D, 8, st_i64)

static inline int op_FLDR_INDEX_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, base, index, scale;
    DECODE_RRRS(operands, rd, base, index, scale);
    char *addr = op_index_addr(vm, base, index, scale, cc_read_i64(vm));
    COMPTIME_CONTAIN(vm, addr, 8, false);
    WATCHPOINT_CHECK(vm, addr, 8, WATCH_READ);
    race_access(vm, addr, 8, RACE_READ);
    cccc_freg_set_f64(vm, rd, ld_f64(addr));
    return 0;
}

static inline int op_FSTR_INDEX_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, base, index, scale;
    DECODE_RRRS(operands, rd, base, index, scale);
    char *addr = op_index_addr(vm, base, index, scale, cc_read_i64(vm));
    COMPTIME_CONTAIN(vm, addr, 8, true);
    race_access(vm, addr, 8, RACE_WRITE);
    st_f64(addr, cccc_freg_get_f64(vm, rd));
    WATCHPOINT_CHECK(vm, addr, 8, WATCH_WRITE);
    return 0;
}

static inline int op_FLDR_INDEX_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, base, index, scale;
    DECODE_RRRS(operands, rd, base, index, scale);
    char *addr = op_index_addr(vm, base, index, scale, cc_read_i64(vm));
    COMPTIME_CONTAIN(vm, addr, 4, false);
    WATCHPOINT_CHECK(vm, addr, 4, WATCH_READ);
    race_access(vm, addr, 4, RACE_READ);
    cccc_freg_set_f32(vm, rd, ld_f32(addr));
    return 0;
}

static inline int op_FSTR_INDEX_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, base, index, scale;
    DECODE_RRRS(operands, rd, base, index, scale);
    char *addr = op_index_addr(vm, base, index, scale, cc_read_i64(vm));
    COMPTIME_CONTAIN(vm, addr, 4, true);
    race_access(vm, addr, 4, RACE_WRITE);
    st_f32(addr, cccc_freg_get_f32(vm, rd));
    WATCHPOINT_CHECK(vm, addr, 4, WATCH_WRITE);
    return 0;
}

// ========== Fused multiply-add ==========

static inline int op_MULI3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1;
    DECODE_RR(operands, rd, rs1);
    unsigned long long imm = (unsigned long long)cc_read_i64(vm);
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)((unsigned long long)vm->regs[rs1] * imm);
    return 0;
}

static inline int op_MULADD3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2, rs3;
    DECODE_RRRR(operands, rd, rs1, rs2, rs3);
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)((unsigned long long)vm->regs[rs1] +
                                   (unsigned long long)vm->regs[rs2] *
                                       (unsigned long long)vm->regs[rs3]);
    return 0;
}

static inline int op_MULADDI3_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs1, rs2;
    DECODE_RRR(operands, rd, rs1, rs2);
    unsigned long long imm = (unsigned long long)cc_read_i64(vm);
    if (rd != REG_ZERO)
        vm->regs[rd] = (long long)((unsigned long long)vm->regs[rs1] +
                                   (unsigned long long)vm->regs[rs2] * imm);
    return 0;
}

// The product lives in a volatile so a host compiler that contracts
// across statements (gcc's default -ffp-contract=fast) cannot turn these
// into a single-rounding fma: they must match FMUL3 + FADD3/FSUB3 exactly.
#define DEFINE_FMA_OP(NAME, TYPE, GET, SET, EXPR)                              \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs1, rs2, rs3;                                           \
        DECODE_RRRR(operands, rd, rs1, rs2, rs3);                              \
        volatile TYPE product = GET(vm, rs2) * GET(vm, rs3);                   \
        TYPE          addend  = GET(vm, rs1);                                  \
        SET(vm, rd, (EXPR));                                                   \
        return 0;                                                              \
    }

DEFINE_FMA_OP(FMADD3, double, cccc_freg_get_f64, cccc_freg_set_f64,
              addend + product)
DEFINE_FMA_OP(FMSUB3, double, cccc_freg_get_f64, cccc_freg_set_f64,
              product - addend)
DEFINE_FMA_OP(FNMSUB3, double, cccc_freg_get_f64, cccc_freg_set_f64,
              addend - product)
DEFINE_FMA_OP(FMADD3_F32, float, cccc_freg_get_f32, cccc_freg_set_f32,
              addend + product)
DEFINE_FMA_OP(FMSUB3_F32, float, cccc_freg_get_f32, cccc_freg_set_f32,
              product - addend)
DEFINE_FMA_OP(FNMSUB3_F32, float, cccc_freg_get_f32, cccc_freg_set_f32,
              addend - product)

// ========== Compare against an immediate ==========

#define DEFINE_CMP_IMM_OP(NAME, TYPE, OPER)                                    \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs1;                                                     \
        DECODE_RR(operands, rd, rs1);                                          \
        long long imm = cc_read_i64(vm);                                       \
        if (rd != REG_ZERO)                                                    \
            vm->regs[rd] = (TYPE)vm->regs[rs1] OPER(TYPE) imm;                 \
        return 0;                                                              \
    }

DEFINE_CMP_IMM_OP(SEQI3, long long, ==)
DEFINE_CMP_IMM_OP(SNEI3, long long, !=)
DEFINE_CMP_IMM_OP(SLTI3, long long, <)
DEFINE_CMP_IMM_OP(SLEI3, long long, <=)
DEFINE_CMP_IMM_OP(SGTI3, long long, >)
DEFINE_CMP_IMM_OP(SGEI3, long long, >=)
DEFINE_CMP_IMM_OP(ULTI3, unsigned long long, <)
DEFINE_CMP_IMM_OP(ULEI3, unsigned long long, <=)
DEFINE_CMP_IMM_OP(UGTI3, unsigned long long, >)
DEFINE_CMP_IMM_OP(UGEI3, unsigned long long, >=)

// ========== Compare and branch ==========

#define DEFINE_BR_OP(NAME, TYPE, OPER)                                         \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rs1, rs2;                                                    \
        DECODE_RR(operands, rs1, rs2);                                         \
        Pc target = cc_read_word(vm);                                          \
        if ((TYPE)vm->regs[rs1] OPER(TYPE) vm->regs[rs2])                      \
            vm->pc = target;                                                   \
        return 0;                                                              \
    }

// [op][rs:8|imm24 signed][target]
#define DEFINE_BR_IMM_OP(NAME, TYPE, OPER)                                     \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        int operands = (int)cc_read_word(vm);                                  \
        int rs       = operands & 0xFF;                                        \
        Pc  target   = cc_read_word(vm);                                       \
        if ((TYPE)vm->regs[rs] OPER(TYPE)(long long)(operands >> 8))           \
            vm->pc = target;                                                   \
        return 0;                                                              \
    }

// [op][rs:8|imm hi24][target][imm lo32]; the immediate is 56 bits,
// sign-extended
#define DEFINE_BR_WIDE_OP(NAME, TYPE, OPER)                                    \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        InstrWord operands = cc_read_word(vm);                                 \
        Pc        target   = cc_read_word(vm);                                 \
        InstrWord lo       = cc_read_word(vm);                                 \
        long long imm =                                                        \
            (long long)((int32_t)operands >> 8) * 0x100000000LL + lo;          \
        if ((TYPE)vm->regs[operands & 0xFF] OPER(TYPE) imm)                    \
            vm->pc = target;                                                   \
        return 0;                                                              \
    }

DEFINE_BR_OP(BEQ3, long long, ==)
DEFINE_BR_OP(BNE3, long long, !=)
DEFINE_BR_OP(BLT3, long long, <)
DEFINE_BR_OP(BLE3, long long, <=)
DEFINE_BR_OP(BULT3, unsigned long long, <)
DEFINE_BR_OP(BULE3, unsigned long long, <=)
DEFINE_BR_IMM_OP(BEQI3, long long, ==)
DEFINE_BR_IMM_OP(BNEI3, long long, !=)
DEFINE_BR_IMM_OP(BLTI3, long long, <)
DEFINE_BR_IMM_OP(BLEI3, long long, <=)
DEFINE_BR_IMM_OP(BGTI3, long long, >)
DEFINE_BR_IMM_OP(BGEI3, long long, >=)
DEFINE_BR_IMM_OP(BULTI3, unsigned long long, <)
DEFINE_BR_IMM_OP(BULEI3, unsigned long long, <=)
DEFINE_BR_IMM_OP(BUGTI3, unsigned long long, >)
DEFINE_BR_IMM_OP(BUGEI3, unsigned long long, >=)
DEFINE_BR_WIDE_OP(BEQW3, long long, ==)
DEFINE_BR_WIDE_OP(BNEW3, long long, !=)
DEFINE_BR_WIDE_OP(BLTW3, long long, <)
DEFINE_BR_WIDE_OP(BLEW3, long long, <=)
DEFINE_BR_WIDE_OP(BGTW3, long long, >)
DEFINE_BR_WIDE_OP(BGEW3, long long, >=)
DEFINE_BR_WIDE_OP(BULTW3, unsigned long long, <)
DEFINE_BR_WIDE_OP(BULEW3, unsigned long long, <=)
DEFINE_BR_WIDE_OP(BUGTW3, unsigned long long, >)
DEFINE_BR_WIDE_OP(BUGEW3, unsigned long long, >=)

// ========== Shift and bitwise ops with an immediate ==========

#define DEFINE_BIT_IMM_OP(NAME, EXPR)                                          \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs1;                                                     \
        DECODE_RR(operands, rd, rs1);                                          \
        long long          imm = cc_read_i64(vm);                              \
        long long          a   = vm->regs[rs1];                                \
        unsigned long long ua  = (unsigned long long)a;                        \
        (void)ua;                                                              \
        if (rd != REG_ZERO)                                                    \
            vm->regs[rd] = (long long)(EXPR);                                  \
        return 0;                                                              \
    }

DEFINE_BIT_IMM_OP(SHLI3, ua << imm)
DEFINE_BIT_IMM_OP(SHRI3, a >> imm)
DEFINE_BIT_IMM_OP(USHRI3, ua >> imm)
DEFINE_BIT_IMM_OP(ANDI3, a &imm)
DEFINE_BIT_IMM_OP(ORI3, a | imm)
DEFINE_BIT_IMM_OP(XORI3, a ^ imm)

// ========== Bit-field extract and insert ==========

static inline unsigned long long bf_mask(int w) {
    return w >= 64 ? ~0ULL : (1ULL << w) - 1;
}

static inline int op_UBFX_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs, off, w;
    DECODE_BF(operands, rd, rs, off, w);
    if (rd != REG_ZERO)
        vm->regs[rd] =
            (long long)(((unsigned long long)vm->regs[rs] >> off) & bf_mask(w));
    return 0;
}

static inline int op_SBFX_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs, off, w;
    DECODE_BF(operands, rd, rs, off, w);
    if (rd != REG_ZERO)
        vm->regs[rd] =
            (long long)((unsigned long long)vm->regs[rs] << (64 - w - off)) >>
            (64 - w);
    return 0;
}

static inline int op_BFI_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    long long fw       = cc_read_word(vm);
    int       rd, rs1, rs2, off, w;
    DECODE_RRR(operands, rd, rs1, rs2);
    DECODE_BFW(fw, off, w);
    unsigned long long m = bf_mask(w);
    if (rd != REG_ZERO)
        vm->regs[rd] =
            (long long)(((unsigned long long)vm->regs[rs1] & ~(m << off)) |
                        (((unsigned long long)vm->regs[rs2] & m) << off));
    return 0;
}

// ========== 32-bit arithmetic with its wrap ==========

#define DEFINE_WRAP_OP(NAME, EXPR, WRAP)                                       \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs1, rs2;                                                \
        DECODE_RRR(operands, rd, rs1, rs2);                                    \
        unsigned long long a = (unsigned long long)vm->regs[rs1];              \
        unsigned long long b = (unsigned long long)vm->regs[rs2];              \
        vm->regs[rd]         = (long long)(WRAP)(EXPR);                        \
        return 0;                                                              \
    }

#define DEFINE_WRAP_IMM_OP(NAME, EXPR, WRAP)                                   \
    static inline int op_##NAME##_fn(VirtualMachine *vm) {                     \
        long long operands = cc_read_word(vm);                                 \
        int       rd, rs1;                                                     \
        DECODE_RR(operands, rd, rs1);                                          \
        unsigned long long imm = (unsigned long long)cc_read_i64(vm);          \
        unsigned long long a   = (unsigned long long)vm->regs[rs1];            \
        vm->regs[rd]           = (long long)(WRAP)(EXPR);                      \
        return 0;                                                              \
    }

DEFINE_WRAP_OP(ADDSX3, a + b, int)
DEFINE_WRAP_OP(ADDZX3, a + b, unsigned)
DEFINE_WRAP_OP(SUBSX3, a - b, int)
DEFINE_WRAP_OP(SUBZX3, a - b, unsigned)
DEFINE_WRAP_OP(MULSX3, a *b, int)
DEFINE_WRAP_OP(MULZX3, a *b, unsigned)
DEFINE_WRAP_IMM_OP(ADDISX3, a + imm, int)
DEFINE_WRAP_IMM_OP(ADDIZX3, a + imm, unsigned)
DEFINE_WRAP_IMM_OP(MULISX3, a *imm, int)
DEFINE_WRAP_IMM_OP(MULIZX3, a *imm, unsigned)
DEFINE_WRAP_IMM_OP(SHLISX3, a << imm, int)
DEFINE_WRAP_IMM_OP(SHLIZX3, a << imm, unsigned)

// Comptime code only dereferences VM memory, so host data a builtin returns
// is handed back as a VM-heap copy.
void *cc_builtin_result_to_vm(VirtualMachine *vm, CcBuiltinRet ret,
                              void *host) {
    size_t n = ret == CC_RET_CSTR
                   ? strlen(host) + 1
                   : (size_t)vm->compiler.comptime.macro_vararg_count * sizeof(Node *);
    void  *copy = cccc_vm_heap_malloc(vm, (long long)n);
    if (copy)
        memcpy(copy, host, n);
    return copy;
}

#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/allocator_interface.h>
#include <sanitizer/msan_interface.h>
#define CCCC_MSAN 1
#define CCCC_FFI_RESULT_INITIALISED(r) __msan_unpoison(&(r), sizeof(r))
#define CCCC_FFI_BUFFER_INITIALISED(p, n) __msan_unpoison((p), (n))
// The start of the heap block `p` points into, or `p`.
static void *msan_block_start(void *p) {
#if __clang_major__ >= 17
    void *begin = (void *)__sanitizer_get_allocated_begin(p);
    return begin ? begin : p;
#else
    return p;
#endif
}
static void ffi_msan_unpoison_block(void *p, int depth) {
    if (!p)
        return;
    p = msan_block_start(p);
    if (!__sanitizer_get_ownership(p))
        return;
    size_t n = __sanitizer_get_allocated_size(p);
    __msan_unpoison(p, n);
    if (depth <= 0)
        return;
    void **words = (void **)p;
    for (size_t i = 0; i < n / sizeof(void *); i++)
        ffi_msan_unpoison_block(words[i], depth - 1);
}
// A returned host allocation and the host allocations it points to.
static inline void ffi_msan_unpoison_pointee(long long result) {
    ffi_msan_unpoison_block((void *)result, 1);
}
static void ffi_msan_unpoison_written(VirtualMachine *vm, const char *name,
                                      const long long *args, int actual_nargs,
                                      uint64_t double_arg_mask,
                                      uint64_t float_arg_mask);
#endif
#endif

// The next buffer of the rotating pool that struct returns land in, so chained
// calls such as f(g(), h()) get different ones. NULL after reporting an error.
static void *next_return_buffer(VirtualMachine *vm) {
    int count = vm->compiler.return_buffer_count;
    if (count <= 0 || count > RETURN_BUFFER_POOL_SIZE) {
        printf("error: invalid return buffer pool metadata\n");
        return NULL;
    }
    int   idx = vm->runtime_return_buffer_index % count;
    void *buf = vm->compiler.return_buffer_pool[idx];
    if (!buf) {
        printf("error: return buffer pool was never allocated\n");
        return NULL;
    }
    vm->runtime_return_buffer_index = (idx + 1) % count;
    if (vm->race_on)
        cc_race_forget(vm, buf, (size_t)vm->compiler.return_buffer_size);
    return buf;
}

void cccc_msan_unpoison(const void *p, size_t size) {
#ifdef CCCC_MSAN
    __msan_unpoison(p, size);
#else
    (void)p;
    (void)size;
#endif
}

// Host pointers handed to a guest callback (a qsort comparator) point into
// host allocations the host library filled.
void cccc_msan_unpoison_callback_args(const long long *args, int nargs) {
#ifdef CCCC_MSAN
    for (int i = 0; i < nargs; i++)
        ffi_msan_unpoison_block((void *)args[i], 2);
#else
    (void)args;
    (void)nargs;
#endif
}
#ifndef CCCC_MSAN
#define ffi_msan_unpoison_pointee(r) ((void)0)
#endif
#ifndef CCCC_FFI_RESULT_INITIALISED
#define CCCC_FFI_RESULT_INITIALISED(r)    ((void)0)
#define CCCC_FFI_BUFFER_INITIALISED(p, n) ((void)0)
#endif

// With `unlocked` set the GIL is released for the call, and taken back before
// the caller touches the VM again.
static void call_host(VirtualMachine *vm, CcHostCall *unlocked, ffi_cif *cif,
                      void *fn, void *ret, void **args) {
    if (unlocked)
        cccc_host_call_begin(vm, unlocked);
    ffi_call(cif, FFI_FN(fn), ret, args);
    if (unlocked)
        cccc_host_call_end(vm, unlocked);
}

// how many bytes are safe to read starting at `p`, or 0 if `p` isn't
// inside any segment the VM knows the extent of. CCCC has no guest/host
// address translation -- a guest pointer already *is* a host pointer  -- so this is a plain range check, mirroring
// is_valid_vm_address (src/cccc/debugger.c). Checked in likely-hit order: data
// segment (string literals), heap, then stack (a %s/vararg buffer could
// technically be a local, though a *format string* living on the stack is
// rare).
static size_t fmt_readable_bound(VirtualMachine *vm, const char *p) {
    if (cc_data_left(vm, p))
        return cc_data_left(vm, p);
    HeapBlockInfo block;
    if (p >= vm->heap_seg && p < vm->heap_end &&
        heap_alloc_find(vm->heap_alloc, p, &block))
        return block.size - (size_t)(p - block.base);
    char *stack_lo = (char *)vm->stack_seg;
    char *stack_hi = (char *)vm->stack_seg + vm->poolsize;
    if (p >= stack_lo && p < stack_hi)
        return (size_t)(stack_hi - p);
    return 0;
}

// --safety=format: the printf-family functions that take their arguments
// directly, and the index of the format string among them.
static const struct {
    const char *name;
    int         fmt_arg;
} printf_family[] = {{"printf", 0},  {"fprintf", 1}, {"dprintf", 1},
                     {"sprintf", 1}, {"snprintf", 2}};

static int report_format_error(VirtualMachine *vm, const char *fn,
                               const char *fmt, const char *what) {
    printf("\n========== FORMAT STRING ERROR ==========\n");
    printf("%s: %s\n", fn, what);
    if (fmt)
        printf("Format:   \"%s\"\n", fmt);
    printf("PC:       0x%llx (offset: %lld)\n", (long long)vm->pc,
           (long long)vm->pc);
    printf("=========================================\n");
    return -1;
}

// Checks a call to a printf-family function against its format string: the
// format is a string, every conversion is a known one, `%n` is not used, the
// call passes at least as many arguments as the format consumes, each
// argument is the kind its conversion reads, and a `%s` argument is not NULL
// or unterminated. A format or string argument whose extent the VM does not
// know (host memory) is not checked. Returns -1 after reporting an error.
static int ffi_format_check(VirtualMachine *vm, const char *name,
                            const long long *args, int nargs,
                            uint64_t double_arg_mask, uint64_t float_arg_mask) {
    int fmt_arg = -1;
    for (size_t i = 0; i < sizeof printf_family / sizeof *printf_family; i++)
        if (!strcmp(name, printf_family[i].name))
            fmt_arg = printf_family[i].fmt_arg;
    if (fmt_arg < 0 || fmt_arg >= nargs)
        return 0;

    const char *fmt = (const char *)args[fmt_arg];
    if (!fmt)
        return report_format_error(vm, name, NULL, "format string is NULL");
    size_t bound = fmt_readable_bound(vm, fmt);
    if (!bound)
        return 0;
    if (!memchr(fmt, 0, bound))
        return report_format_error(vm, name, NULL,
                                   "format string is not terminated");

    int next = fmt_arg + 1; // the argument the next conversion reads
    for (const char *p = fmt; *p; p++) {
        if (*p != '%')
            continue;
        if (*++p == '%')
            continue;
        while (*p && strchr("-+ #0'", *p))
            p++;
        for (int star = 0; star < 2; star++) {
            if (star)
                p += *p == '.';
            if (*p == '*') {
                if (next >= nargs)
                    return report_format_error(
                        vm, name, fmt,
                        "format reads more arguments than the call passes");
                if (next < 64 && ((double_arg_mask | float_arg_mask) >> next & 1))
                    return report_format_error(
                        vm, name, fmt, "'*' width or precision is not an int");
                next++;
                p++;
            } else {
                while (*p >= '0' && *p <= '9')
                    p++;
            }
        }
        while (*p && strchr("hlLqjzt", *p))
            p++;
        char conv = *p;
        if (!conv)
            return report_format_error(vm, name, fmt,
                                       "format ends inside a conversion");
        if (conv == 'n')
            return report_format_error(
                vm, name, fmt, "%n writes through a pointer argument");
        bool is_float = strchr("eEfFgGaA", conv) != NULL;
        if (!is_float && !strchr("diouxXcCsSpbBm", conv)) {
            char what[48];
            snprintf(what, sizeof what, "unknown conversion '%%%c'", conv);
            return report_format_error(vm, name, fmt, what);
        }
        if (conv == 'm')
            continue; // glibc: strerror(errno), takes no argument
        if (next >= nargs)
            return report_format_error(
                vm, name, fmt,
                "format reads more arguments than the call passes");
        bool arg_float =
            next < 64 && ((double_arg_mask | float_arg_mask) >> next & 1);
        if (is_float != arg_float) {
            char what[80];
            snprintf(what, sizeof what,
                     "'%%%c' is given %s argument", conv,
                     arg_float ? "a floating-point" : "an integer or pointer");
            return report_format_error(vm, name, fmt, what);
        }
        if (conv == 's') {
            const char *str = (const char *)args[next];
            if (!str)
                return report_format_error(vm, name, fmt,
                                           "'%s' is given a NULL pointer");
            size_t sb = fmt_readable_bound(vm, str);
            if (sb && !memchr(str, 0, sb))
                return report_format_error(
                    vm, name, fmt, "'%s' is given an unterminated string");
        }
        next++;
    }
    return 0;
}

int cccc_call_native_function(VirtualMachine *vm, void *func_ptr,
                              const char *name, long long *args,
                              int actual_nargs, uint64_t double_arg_mask,
                              uint64_t float_arg_mask, int returns_double,
                              int returns_float, int is_variadic,
                              int num_fixed_args, const FfiSig *sig,
                              bool release_gil, FfiVerdict *verdict) {
    if (!func_ptr) {
        printf("error: native function '%s' not resolved\n",
               name ? name : "<anonymous>");
        return -1;
    }

    FfiCalleeKind kind   = ffi_callee_kind(vm, func_ptr, name, verdict);
    int           policy = cccc_check_ffi_policy(vm, kind, func_ptr, name, actual_nargs,
                                                 is_variadic, num_fixed_args);
    if (policy <= 0)
        return policy;

    if (__builtin_expect(vm->comptime_depth != 0, 0)) {
        if (vm->comptime_hooks->ffi_check(vm, func_ptr, name, args,
                                          actual_nargs))
            return -1;
    }

    void *asked = func_ptr;
    if (__builtin_expect(vm->cancel_used, 0) && name && vm->comptime_depth == 0 &&
        cccc_thrd_cancel_point(vm, name, &func_ptr))
        return 0;

    if (__builtin_expect(vm->flags & CCCC_TYPE_CHECKS, 0))
        cc_safety_clear_host_args(vm, args, actual_nargs);

    if (__builtin_expect(vm->race_on, 0) && name)
        cc_race_library_call(vm, name, args, actual_nargs);

    if (__builtin_expect(vm->flags & CCCC_FORMAT_STR_CHECKS, 0) && name &&
        ffi_format_check(vm, name, args, actual_nargs, double_arg_mask,
                         float_arg_mask))
        return -1;

    FfiCifEntry *entry = cc_ffi_cif_get(
        vm, actual_nargs, num_fixed_args, is_variadic, double_arg_mask,
        float_arg_mask, returns_double, returns_float, sig);
    if (!entry)
        return -1;
    ffi_cif    *cif        = &entry->cif;
    const bool *pad_before = entry->pad_before;
    int         npad       = entry->npad;

    // BOTH mask bits set marks a `long double` variadic argument. The
    // VM carries it as an 8-byte double bit pattern in args[i]; it is widened
    // back to a real host `long double` below so a variadic host callee
    // (glibc printf's %Lf: 80-bit x87 on Linux/x86-64) reads the correct
    // width. On macOS arm64 ffi_type_longdouble aliases ffi_type_double.
    uint64_t     ldouble_arg_mask = double_arg_mask & float_arg_mask;
    long double *ld_scratch       = NULL;
    if (entry->needs_ld_scratch && actual_nargs > 0)
        ld_scratch = alloca((size_t)actual_nargs * sizeof(long double));

    // Float args are stored in the low 32 bits of each 64-bit slot (host is
    // little-endian), so &args[i] is also a valid ffi_type_float source.
    void **arg_ptrs = alloca(
        (size_t)(actual_nargs + npad > 0 ? actual_nargs + npad : 1) *
        sizeof(void *));
    static const uint64_t pad_word = 0;
    void                **slot     = arg_ptrs;
    void **callback_ptrs =
        sig && sig->callbacks ? alloca((size_t)sig->nargs * sizeof(void *))
                              : NULL;
    for (int i = 0; i < actual_nargs; i++, slot++) {
        if (pad_before && pad_before[i])
            *slot++ = (void *)&pad_word;
        if (sig && i < sig->nargs && sig->arg_kinds[i] == FFI_SLOT_CALLBACK) {
            if (cc_ffi_callback_arg(vm, args[i], sig->callbacks[i], name,
                                    &callback_ptrs[i]) != 0)
                return -1;
            *slot = &callback_ptrs[i];
        } else if (sig && i < sig->nargs && sig->arg_kinds[i] == FFI_SLOT_ADDR) {
            // The slot holds the value's address; the callee gets a copy.
            *slot = alloca(sig->args[i]->size);
            memcpy(*slot, (void *)args[i], sig->args[i]->size);
        } else if ((sig && i < sig->nargs &&
                    sig->arg_kinds[i] == FFI_SLOT_LDOUBLE) ||
                   (i < 64 && (ldouble_arg_mask & (1ULL << i)))) {
            // widen the carried 8-byte double bit pattern to a real
            // host `long double` object for libffi to read.
            double d;
            memcpy(&d, &args[i], sizeof d);
            ld_scratch[i] = (long double)d;
            *slot         = &ld_scratch[i];
        } else {
            *slot = &args[i];
        }
    }

    VirtualMachine **ffi_vm       = &cccc_tls_ffi_vm;
    VirtualMachine  *saved_ffi_vm = *ffi_vm;
    *ffi_vm                       = vm;
    if (__builtin_expect(vm->comptime_depth != 0, 0))
        cccc_host_native_enter(name);

    // A host holding one of the program's callbacks can call back from a
    // thread of its own, and a host call that blocks must leave the program's
    // other threads running. A comptime run, or a thread holding the GIL more
    // than once, keeps it.
    CcHostCall  host_call;
    CcHostCall *unlocked =
        release_gil &&
                (vm->compiler.ffi_closures.used || vm->thread_records) &&
                vm->comptime_depth == 0 && vm->gil_depth == 1 &&
                cccc_gil_held(vm)
            ? &host_call
            : NULL;
    int         status_code = 0;
    if (sig && sig->ret_kind == FFI_SLOT_LDOUBLE) {
        long double result;
        call_host(vm, unlocked, cif, func_ptr, &result, arg_ptrs);
        CCCC_FFI_RESULT_INITIALISED(result);
        cccc_freg_set_f64(vm, FREG_A0, (double)result);
    } else if (sig && sig->ret_kind == FFI_SLOT_HALF) {
        float result;
        call_host(vm, unlocked, cif, func_ptr, &result, arg_ptrs);
        CCCC_FFI_RESULT_INITIALISED(result);
        uint32_t bits;
        memcpy(&bits, &result, sizeof bits);
        cccc_freg_set_f32(vm, FREG_A0, result);
        vm->regs[REG_A0] = (long long)(unsigned short)bits;
    } else if (sig && sig->ret_kind == FFI_SLOT_ADDR) {
        // The shared buffer pool is only taken from with the GIL held.
        void *result =
            unlocked ? alloca(sig->ret->size) : next_return_buffer(vm);
        if (result) {
            call_host(vm, unlocked, cif, func_ptr, result, arg_ptrs);
            if (unlocked) {
                void *buf = next_return_buffer(vm);
                if (buf)
                    memcpy(buf, result, sig->ret->size);
                result = buf;
            }
        }
        if (result) {
            CCCC_FFI_BUFFER_INITIALISED(result, sig->ret->size);
            vm->regs[REG_A0] = (long long)(intptr_t)result;
        } else {
            status_code = -1;
        }
    } else if (returns_float) {
        float result;
        call_host(vm, unlocked, cif, func_ptr, &result, arg_ptrs);
        CCCC_FFI_RESULT_INITIALISED(result);
        cccc_freg_set_f32(vm, FREG_A0, result);
    } else if (returns_double) {
        double result;
        call_host(vm, unlocked, cif, func_ptr, &result, arg_ptrs);
        CCCC_FFI_RESULT_INITIALISED(result);
        cccc_freg_set_f64(vm, FREG_A0, result);
    } else {
        long long result;
        call_host(vm, unlocked, cif, func_ptr, &result, arg_ptrs);
        CCCC_FFI_RESULT_INITIALISED(result);
        ffi_msan_unpoison_pointee(result);
        if (kind == FFI_CALLEE_BUILTIN || vm->comptime_depth != 0)
            vm->comptime_hooks->ffi_result(vm, func_ptr, name, args,
                                           actual_nargs, &result);
        if (sig && sig->ret_kind == FFI_SLOT_CALLBACK)
            result = cc_ffi_closure_guest_fn(vm, result);
        vm->regs[REG_A0] = result;
    }

#ifdef CCCC_MSAN
    ffi_msan_unpoison_written(vm, name, args, actual_nargs, double_arg_mask,
                              float_arg_mask);
#endif
    if (__builtin_expect(vm->comptime_depth != 0, 0))
        cccc_host_native_leave();
    *ffi_vm = saved_ffi_vm;
    if (__builtin_expect(func_ptr != asked, 0))
        cccc_thrd_cancel_after_sleep(vm);

    return status_code;
}

#ifdef CCCC_MSAN
// ---- host-function write extents for the MSAN unpoison pass ----
//
// A host call may write guest memory with no VM hook. Under MSAN each such
// range is unpoisoned after the call; unclassified names fall back to the
// whole allocation each pointer argument reaches.

typedef enum {
    FFI_SHADOW_DEFAULT = 0, // unclassified: today's whole-allocation clear
    FFI_SHADOW_HANDLED,     // memcpy/memmove: the shim already propagated; skip
                            // entirely
    FFI_SHADOW_READONLY,    // never writes through any pointer arg: no clear at
                            // all
    FFI_SHADOW_BOUNDED,     // writes only [args[out_arg], args[out_arg]+len):
                            // narrow the clear to that
    FFI_SHADOW_PRINTF, // printf family: writes only out_arg (if any), UNLESS
                       // the format string (fmt_arg) contains %n -- then every
                       // pointer-shaped argument is unknown-write and falls
                       // back to FFI_SHADOW_DEFAULT. See.
} FfiShadowClass;

typedef struct FfiShadowRule {
    const char    *name;
    FfiShadowClass class_;
    int out_arg;  // BOUNDED/PRINTF: index of the pointer arg written, or -1 if
                  // none
    int len_arg;  // BOUNDED/PRINTF: index of the integer arg giving the length,
                  // or -1 for fixed_len
    int len_arg2; // BOUNDED: second length arg to multiply in (fread's nmemb),
                  // or -1
    size_t fixed_len; // BOUNDED: used when len_arg == -1 (a statically-known
                      // length)
    int  fmt_arg;     // PRINTF: index of the format-string argument, else -1
    bool other_args_readonly; // BOUNDED only: every pointer-shaped argument
                              // besides out_arg is never written through
                              // (e.g. strtol's nptr) -- skip the default
                              // whole-object clear for them instead of
                              // applying it. Defaults to false (0) for
                              // every existing row's positional
                              // initializer, so it can only ever narrow
                              // clearing relative to today's behavior,
                              // never widen it.
} FfiShadowRule;

static const FfiShadowRule ffi_shadow_rules[] = {
    // Folds in what used to be two ad hoc strcmp(ff->name, ...) checks.
    {"memcpy", FFI_SHADOW_HANDLED, 0, -1, -1, 0, -1},
    {"memmove", FFI_SHADOW_HANDLED, 0, -1, -1, 0, -1},
    // wrap_qsort (src/stdlib/stdlib.c) does its own shadow bookkeeping
    // around the host qsort() call -- preserves the shadow across the sort
    // when the array's elements carry a uniform shadow pattern (checked
    // both before and after, to catch a comparator that writes through its
    // arguments), otherwise clears [base, base+nmemb*size) -- narrower than
    // this backstop's whole-allocation default, since that's the exact
    // range a host qsort() call can touch. Nothing left for this backstop
    // to do for qsort's other arguments (nmemb, size, the comparator's
    // code address) since none of them are heap pointers.
    {"qsort", FFI_SHADOW_HANDLED, 0, -1, -1, 0, -1},

    // Never write through a pointer argument.
    {"strlen", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"strcmp", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"strncmp", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"memcmp", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"strchr", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"strrchr", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"strstr", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"fwrite", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"puts", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"fputs", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"atoi", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"atol", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    {"atof", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},
    // the host bsearch writes through no argument at all -- only
    // reads the array to find a match. Its comparator runs guest code via
    // the same trampoline as qsort's, and that code is fully
    // shadow-tracked like any other guest execution, so there's no
    // unobserved write to account for here.
    {"bsearch", FFI_SHADOW_READONLY, 0, -1, -1, 0, -1},

    // Write only a statically-known extent through one designated arg.
    // Every *other* pointer-shaped argument to these calls still falls
    // through to the default whole-allocation clear below -- narrowing is
    // per-argument, not per-call.
    {"memset", FFI_SHADOW_BOUNDED, 0, 2, -1, 0, -1},
    {"fread", FFI_SHADOW_BOUNDED, 0, 1, 2, 0,
     -1}, // len = size(arg1) * nmemb(arg2)
    {"fgets", FFI_SHADOW_BOUNDED, 0, 1, -1, 0, -1},
    {"strncpy", FFI_SHADOW_BOUNDED, 0, 2, -1, 0, -1},
    // strtol/strtod and the rest of the strto*/wcsto* family write a single
    // pointer (*endptr) through arg 1, a fixed sizeof(char*) bytes --
    // there's no argument to read a length from.: strtof/strtold/
    // strtoll/strtoul/strtoull and the wcsto* family take the identical
    // (const {char,wchar_t} *nptr, {char,wchar_t} **endptr, ...) shape as
    // strtol/strtod and were missing this entry, falling through to the
    // default whole-allocation clear. arg 0 (nptr) is never written by any
    // of these calls -- other_args_readonly=true skips the default clear
    // for it (and any other non-out_arg pointer argument) entirely, rather
    // than just narrowing it.
    {"strtol", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtod", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtof", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtold", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtoll", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtoul", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtoull", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtoimax", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"strtoumax", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstoimax", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstoumax", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstol", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstod", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstof", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstold", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstoll", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstoul", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},
    {"wcstoull", FFI_SHADOW_BOUNDED, 1, -1, -1, sizeof(char *), -1, true},

    // printf family. Every argument other than the designated output
    // buffer (if any) is read-only UNLESS the format string contains a %n
    // conversion, which can write through any pointer-shaped argument
    // (including a variadic one) -- ffi_shadow_backstop checks the format
    // string at the call site and demotes to FFI_SHADOW_DEFAULT whenever it
    // can't prove %n is absent (unreadable pointer, non-literal content it
    // can't scan confidently, or an actual %n), so this can only preserve
    // or improve the no-false-positive property, never regress it.
    {"printf", FFI_SHADOW_PRINTF, -1, -1, -1, 0, 0},
    {"fprintf", FFI_SHADOW_PRINTF, -1, -1, -1, 0, 1},
    {"sprintf", FFI_SHADOW_PRINTF, 0, -1, -1, 0,
     1}, // unbounded write extent: out_arg still
         // falls through to the whole-allocation clear
    {"snprintf", FFI_SHADOW_PRINTF, 0, 1, -1, 0,
     2}, // bounded write: narrows like FFI_SHADOW_BOUNDED

    // Deliberately left unclassified (default whole-allocation clear):
    // scanf/sscanf/fscanf (write through *every* pointer argument by
    // design, so the PRINTF tier doesn't apply); vprintf/vsprintf/
    // vsnprintf/vfprintf (the va_list argument is itself written through as
    // iteration state, and its pointees aren't reachable from args[] --
    // possible follow-up); struct out-params like stat/gettimeofday/
    // localtime_r/getaddrinfo/sigaction (safe by omission, which is the
    // point of this table: absence keeps today's sound-but-lossy default).
    // qsort/bsearch are handled/classified above instead of falling
    // here: qsort restores shadow coverage across the sort in the common
    // uniform-element case via wrap_qsort's own bookkeeping rather than
    // this table's generic per-argument narrowing, and bsearch's host half
    // never writes at all.
};

// Returns the classification rule for `name`, or NULL if unclassified
// (caller should treat that as FFI_SHADOW_DEFAULT).
static const FfiShadowRule *ffi_shadow_classify(const char *name) {
    for (size_t i = 0;
         i < sizeof(ffi_shadow_rules) / sizeof(ffi_shadow_rules[0]); i++) {
        if (strcmp(ffi_shadow_rules[i].name, name) == 0)
            return &ffi_shadow_rules[i];
    }
    return NULL;
}

// conservative %n scan -- true if `fmt` may contain a %n conversion,
// or if it can't be scanned with confidence at all (unreadable pointer, no
// NUL within the readable bound, an unrecognised conversion character).
// Only ever returns false when the format string is provably %n-free, which
// is what lets ffi_shadow_backstop treat every non-%n argument as read-only
// without risking a missed write. Deliberately not shared with parse.c's
// validate_format_call -- that operates on compile-time AST nodes for
// -Wformat diagnostics, this operates on a raw guest pointer at runtime.
static bool fmt_may_write_via_percent_n(VirtualMachine *vm, const char *fmt) {
    size_t bound = fmt_readable_bound(vm, fmt);
    if (bound == 0)
        return true; // can't even confirm the pointer is valid: bail
                     // conservatively
    for (size_t i = 0; i < bound; i++) {
        char c = fmt[i];
        if (c == '\0')
            return false; // scanned the whole string, no %n found
        if (c != '%')
            continue;
        if (++i >= bound)
            return true; // truncated conversion: bail conservatively
        if (fmt[i] == '%')
            continue;    // %% literal
        // Flags
        while (i < bound && strchr("-+ #0'", fmt[i]))
            i++;
        // Width (digits or '*')
        if (i < bound && fmt[i] == '*')
            i++;
        else
            while (i < bound && fmt[i] >= '0' && fmt[i] <= '9')
                i++;
        // Precision
        if (i < bound && fmt[i] == '.') {
            i++;
            if (i < bound && fmt[i] == '*')
                i++;
            else
                while (i < bound && fmt[i] >= '0' && fmt[i] <= '9')
                    i++;
        }
        // Length modifiers
        while (i < bound && strchr("hlLqjzt", fmt[i]))
            i++;
        if (i >= bound)
            return true; // truncated conversion: bail conservatively
        char conv = fmt[i];
        if (conv == 'n')
            return true;
        if (!strchr("diouxXeEfFgGaAcspm", conv))
            return true; // unrecognised conversion: bail conservatively
        // recognised, non-%n conversion: continue scanning
    }
    return true; // ran off the readable bound without a NUL: bail
                 // conservatively
}

// Resolves the range an MSan unpoison covers for a pointer-shaped FFI
// argument. A heap address clears its whole tracked allocation (an interior
// pointer still clears the bytes before it) and freed allocations are
// excluded. A data-segment address carries no block record, so the only sound
// bound is the rest of the emitted data segment, [ptr, vm->data_ptr), not
// vm->data_committed, which is a coarse upfront reservation many times larger
// than any real global. Heap addresses that resolve to no tracked allocation
// get no clear.
static bool ffi_shadow_clear_extent(VirtualMachine *vm, long long ptr,
                                    void **out_base, size_t *out_len,
                                    bool include_stack) {
    HeapBlockInfo block;
    if (ptr >= (long long)vm->heap_seg && ptr < (long long)vm->heap_end &&
        heap_alloc_find(vm->heap_alloc, (void *)ptr, &block)) {
        *out_base = block.base;
        *out_len  = block.size;
        return true;
    }
    if (cc_data_left(vm, (char *)ptr)) {
        *out_base = (void *)ptr;
        *out_len  = cc_data_left(vm, (char *)ptr);
        return true;
    }
    // TODO(#288): a stack object has no recoverable extent; the MSan
    // unpoisoning takes a fixed window.
    if (include_stack && (char *)ptr >= (char *)vm->sp &&
        (char *)ptr < (char *)vm->initial_bp) {
        size_t window = (size_t)((char *)vm->initial_bp - (char *)ptr);
        *out_base     = (void *)ptr;
        *out_len      = window < 4096 ? window : 4096;
        return true;
    }
    return false;
}

// Shared by op_CALLF_fn and op_CALLN_fn: visits every guest range a host call
// may write through, so MSan's unpoisoning also covers an unclassified host
// function reached through a function pointer or dlsym'd symbol. See
// ffi_shadow_classify above for the per-name classification this drives.
typedef void (*FfiWrittenFn)(VirtualMachine *vm, void *ptr, size_t len);

// Calls fn on every guest range the host call `name` may write through.
static void ffi_for_written_ranges(VirtualMachine *vm, const char *name,
                                   const long long *args, int actual_nargs,
                                   uint64_t double_arg_mask,
                                   uint64_t float_arg_mask, FfiWrittenFn fn,
                                   bool include_stack) {
    const FfiShadowRule *rule = ffi_shadow_classify(name);
    FfiShadowClass       cls  = rule ? rule->class_ : FFI_SHADOW_DEFAULT;

    if (cls == FFI_SHADOW_PRINTF) {
        const char *fmt = (rule->fmt_arg >= 0 && rule->fmt_arg < actual_nargs)
                              ? (const char *)args[rule->fmt_arg]
                              : NULL;
        if (!fmt || fmt_may_write_via_percent_n(vm, fmt))
            cls = FFI_SHADOW_DEFAULT; // can't prove %n-free: today's
                                      // whole-allocation clear
    }

    if (cls == FFI_SHADOW_HANDLED)
        return;

    for (int i = 0; i < actual_nargs && i < 64; i++) {
        if ((float_arg_mask | double_arg_mask) & (1ULL << i))
            continue; // not a pointer-shaped argument

        if (cls == FFI_SHADOW_READONLY)
            continue; // never writes: no clear needed for any arg

        if ((cls == FFI_SHADOW_BOUNDED || cls == FFI_SHADOW_PRINTF) &&
            i == rule->out_arg) {
            // Narrow the clear to the statically-known extent this call
            // writes through this specific argument (or fall through to the
            // default whole-allocation clear below, for a PRINTF rule with
            // no len_arg -- e.g. sprintf, whose write extent isn't
            // statically bounded). Every *other* pointer-shaped argument
            // (checked on the next loop iteration) still gets the default
            // whole-allocation clear -- narrowing is per-argument.
            if (rule->len_arg >= 0 || rule->fixed_len > 0) {
                size_t len = rule->fixed_len;
                if (rule->len_arg >= 0 && rule->len_arg < actual_nargs) {
                    long long l = args[rule->len_arg];
                    len         = (l > 0) ? (size_t)l : 0;
                    if (rule->len_arg2 >= 0 && rule->len_arg2 < actual_nargs) {
                        long long l2 =
                            args[rule->len_arg2]; // e.g. fread's nmemb
                        if (l2 <= 0 || len == 0) {
                            len = 0;
                        } else if (len > SIZE_MAX / (size_t)l2) {
                            len = SIZE_MAX; // overflow: clamp; the
                                            // allocation-size clamp below still
                                            // applies
                        } else {
                            len *= (size_t)l2;
                        }
                    }
                }
                void  *base;
                size_t obj_len;
                if (ffi_shadow_clear_extent(vm, args[i], &base, &obj_len,
                                        include_stack)) {
                    size_t off       = (size_t)((char *)args[i] - (char *)base);
                    size_t remaining = obj_len - off;
                    if (len > remaining)
                        len = remaining; // a short/clamped read cleared a
                                         // superset: still sound
                    fn(vm, (void *)args[i], len);
                }
                continue;
            }
            // else: fall through to the default whole-allocation clear.
        }

        if (cls == FFI_SHADOW_PRINTF)
            continue; // a %n-free printf-family call reads every argument
                      // other than its designated out_arg (if any) -- e.g.
                      // %d/%s/%p values -- never writes through them.

        if (cls == FFI_SHADOW_BOUNDED && rule->other_args_readonly)
            continue; // every pointer arg besides out_arg is
                      // statically known to be read-only for this call
                      // (e.g. strtol's nptr) -- no clear needed.

        // Default: unclassified name, or a BOUNDED call's non-designated
        // pointer argument -- whole-object clear, heap or global
        // (ffi_shadow_clear_extent).
        void  *base;
        size_t obj_len;
        if (ffi_shadow_clear_extent(vm, args[i], &base, &obj_len,
                                        include_stack))
            fn(vm, base, obj_len);
    }
}

static void ffi_msan_unpoison_range(VirtualMachine *vm, void *ptr, size_t len) {
    (void)vm;
    __msan_unpoison(ptr, len);
    // Host blocks the call stored there, as scandir does through `&list`.
    void **words = (void **)(((uintptr_t)ptr + 7) & ~(uintptr_t)7);
    for (; (char *)(words + 1) <= (char *)ptr + len; words++)
        ffi_msan_unpoison_block(*words, 1);
}

static void ffi_msan_unpoison_written(VirtualMachine *vm, const char *name,
                                      const long long *args, int actual_nargs,
                                      uint64_t double_arg_mask,
                                      uint64_t float_arg_mask) {
    ffi_for_written_ranges(vm, name, args, actual_nargs, double_arg_mask,
                           float_arg_mask, ffi_msan_unpoison_range, true);
    // A host handle (FTS *, DIR *) the call may refill with its own allocations.
    for (int i = 0; i < actual_nargs && i < 64; i++)
        if (!((float_arg_mask | double_arg_mask) & (1ULL << i)))
            ffi_msan_unpoison_block((void *)args[i], 1);
}
#endif

static inline int op_CALLF_fn(VirtualMachine *vm) {
    // Foreign function call using register-based calling convention
    // Operands: [ffi_idx, nargs, double_arg_mask, float_arg_mask]
    int      func_idx        = (int)cc_read_word(vm);
    int      actual_nargs    = (int)cc_read_word(vm);
    uint64_t double_arg_mask = (uint64_t)cc_read_i64(vm);
    uint64_t float_arg_mask  = (uint64_t)cc_read_i64(vm);

    if (func_idx < 0 || func_idx >= vm->compiler.ffi_count) {
        printf("error: invalid FFI function index: %d\n", func_idx);
        return -1;
    }

    ForeignFunc *ff = &vm->compiler.ffi_table[func_idx];
    if (!ff->func_ptr) {
        printf("error: FFI function '%s' not resolved\n", ff->name);
        return -1;
    }

    if (vm->debug_vm)
        printf("CALLF: calling %s with %d args (fixed: %d, variadic: %d, "
               "double_mask: 0x%llx, float_mask: 0x%llx)\n",
               ff->name, actual_nargs, ff->num_fixed_args, ff->is_variadic,
               (unsigned long long)double_arg_mask,
               (unsigned long long)float_arg_mask);

    enum { CALLF_STACK_ARG_SLOTS = 32 };
    long long  stack_args_buf[CALLF_STACK_ARG_SLOTS];
    long long *heap_args = NULL;
    long long *args      = stack_args_buf;
    if (actual_nargs > CALLF_STACK_ARG_SLOTS) {
        heap_args = malloc((size_t)actual_nargs * sizeof(long long));
        if (!heap_args) {
            printf("error: failed to allocate args for FFI\n");
            return -1;
        }
        args = heap_args;
    }

    for (int i = 0; i < actual_nargs; i++) {
        if (i < 8)
            args[i] = vm->regs[REG_A0 + i];
        else
            args[i] = vm->sp[i - 8];

        if (vm->debug_vm)
            printf("  arg[%d] = 0x%llx (%lld) [%s]\n", i, args[i], args[i],
                   (i < 64 && (float_arg_mask & double_arg_mask & (1ULL << i)))
                       ? "long double"
                   : (i < 64 && (float_arg_mask & (1ULL << i)))  ? "float"
                   : (i < 64 && (double_arg_mask & (1ULL << i))) ? "double"
                                                                 : "int");
    }

    int rc = cccc_call_native_function(
        vm, ff->func_ptr, ff->name, args, actual_nargs, double_arg_mask,
        float_arg_mask, ff->returns_double, ff->returns_float, ff->is_variadic,
        ff->num_fixed_args,
        ff->sig && ff->is_dynamic_placeholder
            ? vm->compiler.ffi_sigs[ff->sig - 1]
            : NULL,
        ff->is_dynamic_placeholder, &ff->verdict);
    free(heap_args);
    return rc;
}

// ========== Struct Return Buffer Support ==========

static inline int op_RETBUF_fn(VirtualMachine *vm) {
    void *buf = next_return_buffer(vm);
    if (!buf)
        return -1;
    vm->regs[REG_A0] = (long long)buf;
    return 0;
}

static inline int op_BTRAP_fn(VirtualMachine *vm) {
    if (vm->flags & CCCC_ENABLE_DEBUGGER) {
        cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_TRAP});
        return 0;
    }
    fprintf(stderr, "BTRAP: trap executed at PC %u\n", vm->pc);
    return -1;
}

// ========== VM-Managed Signal Handling ==========

/* Returns true if sig cannot be caught or ignored (SIGKILL, SIGSTOP) */
static inline bool sig_is_uncatchable(int sig) {
#if defined(SIGKILL) && defined(SIGSTOP)
    return sig == SIGKILL || sig == SIGSTOP;
#elif defined(SIGKILL)
    return sig == SIGKILL;
#else
    return false;
#endif
}

static inline int op_VSIGNAL_fn(VirtualMachine *vm) {
    int       sig  = (int)vm->regs[REG_A0];
    long long func = vm->regs[REG_A1];

    if (sig <= 0 || sig >= CCCC_NSIG || sig_is_uncatchable(sig)) {
        vm->regs[REG_A0] = -1; /* SIG_ERR */
        return 0;
    }

    SigSlot *slot = &vm->vm_sigslots[sig];

    /* Return old handler representation */
    long long old;
    if (slot->action == 1)
        old = 1; /* SIG_IGN */
    else if (slot->action == 2)
        old = slot->handler_fn;
    else
        old = 0; /* SIG_DFL */
    vm->regs[REG_A0] = old;

    if (func == 0) {
        /* SIG_DFL: restore host default */
        slot->action     = 0;
        slot->handler_fn = 0;
        if (cccc_set_guest_signal_action(sig, 0) != 0)
            vm->regs[REG_A0] = -1;
    } else if (func == 1) {
        /* SIG_IGN: ignore on both VM and host */
        slot->action     = 1;
        slot->handler_fn = 0;
        if (cccc_set_guest_signal_action(sig, 1) != 0)
            vm->regs[REG_A0] = -1;
    } else {
        /* VM function pointer: install async-safe shim as native handler */
        slot->action     = 2;
        slot->handler_fn = func;
        if (cccc_set_guest_signal_action(sig, 2) != 0)
            vm->regs[REG_A0] = -1;
    }
    return 0;
}

static inline int op_VRAISE_fn(VirtualMachine *vm) {
    int sig = (int)vm->regs[REG_A0];

    if (sig <= 0 || sig >= CCCC_NSIG) {
        vm->regs[REG_A0] = -1;
        return 0;
    }

    /* SIGTRAP with debugger active: break into REPL */
#ifdef SIGTRAP
    if (sig == SIGTRAP && (vm->flags & CCCC_ENABLE_DEBUGGER)) {
        cc_debug_stop(vm,
                      &(DbgStop){.reason = DBG_STOP_TRAP, .signal = SIGTRAP});
        vm->regs[REG_A0] = 0;
        return 0;
    }
#endif

    /* raise() of a blocked signal marks it pending, as the dispatch loop's
       poll does; it is delivered once the signal is unblocked. */
    if (vm->sig_blocked & (1u << (unsigned)(sig - 1))) {
        _cccc_pending[sig] = 1;
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
        vm->regs[REG_A0]   = 0;
        return 0;
    }

    SigSlot *slot = &vm->vm_sigslots[sig];
    switch (slot->action) {
        case 1:   /* IGN */
            vm->regs[REG_A0] = 0;
            return 0;
        case 2: { /* VM handler: push return address and jump to handler */
            Pc target = cc_guest_fn_entry(vm, slot->handler_fn);
            if (target == CCCC_INVALID_PC || target > vm->text_ptr) {
                fprintf(stderr,
                        "error: invalid signal handler address for sig %d\n",
                        sig);
                return -1;
            }
            if (check_stack_overflow(vm, 1))
                return -1;
            cccc_signal_can_nest(vm);
            *--vm->sp = (long long)vm->pc;
            vm->regs[REG_A0] = (long long)sig;
            cccc_signal_enter_handler(vm, sig, /*async=*/false);
            vm->pc = target;
            return 0; /* dispatch loop will goto dispatch → execute handler */
        }
        default:      /* DFL: delegate to host */
            vm->regs[REG_A0] = (long long)raise(sig);
            return 0;
    }
}

// ========== Bit-Manipulation Builtins ==========

static inline int op_CLZ_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long width = cc_read_i64(vm);
    long long val   = vm->regs[rs];
    long long result;
    if (width <= 32)
        result = (val == 0) ? 32 : __builtin_clz((unsigned int)(uint32_t)val);
    else
        result = (val == 0) ? 64 : __builtin_clzll((unsigned long long)val);
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_CTZ_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long width = cc_read_i64(vm);
    long long val   = vm->regs[rs];
    long long result;
    if (width <= 32)
        result = (val == 0) ? 32 : __builtin_ctz((unsigned int)(uint32_t)val);
    else
        result = (val == 0) ? 64 : __builtin_ctzll((unsigned long long)val);
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_POPCOUNT_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long result = __builtin_popcountll((unsigned long long)vm->regs[rs]);
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_FFS_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long width = cc_read_i64(vm);
    long long val   = vm->regs[rs];
    long long result;
    if (width <= 32)
        result =
            __builtin_ffs((int)(int32_t)val); // returns 0 for 0, spec-defined
    else
        result = __builtin_ffsll((long long)val);
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

static inline int op_BSWAP_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd, rs;
    DECODE_RR(operands, rd, rs);
    long long byte_width = cc_read_i64(vm);
    long long val        = vm->regs[rs];
    long long result;
    if (byte_width <= 2)
        result = (long long)__builtin_bswap16((uint16_t)val);
    else if (byte_width <= 4)
        result = (long long)__builtin_bswap32((uint32_t)val);
    else
        result = (long long)__builtin_bswap64((uint64_t)val);
    if (rd != REG_ZERO)
        vm->regs[rd] = result;
    return 0;
}

// ========== Checked Arithmetic Builtins ==========

static inline int op_IOVFL_fn(VirtualMachine *vm) {
    // Operand: (op_type << 8) | (size_bytes << 1) | is_unsigned
    // op_type: 0=add, 1=sub, 2=mul
    // Inputs: a=regs[REG_A0], b=regs[REG_A1], ptr=regs[REG_A2]
    // Output: overflow bool in regs[REG_A0]; result stored via ptr
    long long packed   = cc_read_i64(vm);
    int       op_type  = (int)((packed >> 8) & 0xFF);
    int       size_enc = (int)(packed & 0xFF);
    int       nbytes   = (size_enc >> 1) & 0x7F;
    int       unsign   = size_enc & 1;

    long long a        = vm->regs[REG_A0];
    long long b        = vm->regs[REG_A1];
    void     *ptr      = (void *)vm->regs[REG_A2];
    COMPTIME_CONTAIN(vm, ptr, (size_t)nbytes, true);

    int       overflow = 0;
    long long result   = 0;

    if (!unsign) {
        // For widths <= 4 bytes the operands fit in 32 bits, so computing in
        // signed 64-bit cannot overflow and the range check below is valid.
        // The 8-byte case must NOT pre-compute a * b in long long here — that
        // overflows (host UB); it is handled separately via the host builtins.
        if (nbytes <= 4) {
            switch (op_type) {
                case 0:
                    result = a + b;
                    break;
                case 1:
                    result = a - b;
                    break;
                case 2:
                    result = a * b;
                    break;
            }
        }
        if (nbytes <= 1) {
            overflow = (result < -128 || result > 127);
            if (ptr)
                *(int8_t *)ptr = (int8_t)result;
        } else if (nbytes <= 2) {
            overflow = (result < -32768 || result > 32767);
            if (ptr)
                *(int16_t *)ptr = (int16_t)result;
        } else if (nbytes <= 4) {
            overflow = (result < (long long)INT32_MIN ||
                        result > (long long)INT32_MAX);
            if (ptr)
                *(int32_t *)ptr = (int32_t)result;
        } else {
            // 64-bit signed: use host overflow detection
            long long r64;
            if (op_type == 0)
                overflow = __builtin_add_overflow(a, b, &r64);
            else if (op_type == 1)
                overflow = __builtin_sub_overflow(a, b, &r64);
            else
                overflow = __builtin_mul_overflow(a, b, &r64);
            result = r64;
            if (ptr)
                *(int64_t *)ptr = r64;
        }
    } else {
        // Unsigned overflow: compute in 64-bit with masking
        unsigned long long ua = (unsigned long long)a;
        unsigned long long ub = (unsigned long long)b;
        unsigned long long ur;
        switch (op_type) {
            case 0:
                ur = ua + ub;
                break;
            case 1:
                ur = ua - ub;
                break;
            default:
                ur = ua * ub;
                break;
        }
        unsigned long long mask =
            (nbytes >= 8) ? UINT64_MAX : ((1ULL << (nbytes * 8)) - 1ULL);
        unsigned long long truncated = ur & mask;
        if (nbytes <= 1) {
            overflow = (ur != truncated);
            if (ptr)
                *(uint8_t *)ptr = (uint8_t)truncated;
        } else if (nbytes <= 2) {
            overflow = (ur != truncated);
            if (ptr)
                *(uint16_t *)ptr = (uint16_t)truncated;
        } else if (nbytes <= 4) {
            overflow = (ur != truncated);
            if (ptr)
                *(uint32_t *)ptr = (uint32_t)truncated;
        } else {
            unsigned long long r64u;
            if (op_type == 0)
                overflow = __builtin_add_overflow(ua, ub, &r64u);
            else if (op_type == 1)
                overflow = __builtin_sub_overflow(ua, ub, &r64u);
            else
                overflow = __builtin_mul_overflow(ua, ub, &r64u);
            if (ptr)
                *(uint64_t *)ptr = r64u;
        }
        result = (long long)truncated;
    }

    vm->regs[REG_A0] = overflow ? 1 : 0;
    return 0;
}

// ========== Fused bp-relative (local) load/store ==========
// These replace the common LEA3+LDR/STR two-opcode sequence for local vars.

// TODO(#529): the *_LOCAL loads and stores do not check watchpoints.
static inline int op_LDR_LOCAL_B_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 1, RACE_READ);
    if (rd != REG_ZERO)
        vm->regs[rd] = *(signed char *)(vm->bp + offset);
    return 0;
}

static inline int op_LDR_LOCAL_H_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 2, RACE_READ);
    if (rd != REG_ZERO)
        vm->regs[rd] = *(short *)(vm->bp + offset);
    return 0;
}

static inline int op_LDR_LOCAL_W_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 4, RACE_READ);
    if (rd != REG_ZERO)
        vm->regs[rd] = *(int *)(vm->bp + offset);
    return 0;
}

static inline int op_LDR_LOCAL_UB_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 1, RACE_READ);
    if (rd != REG_ZERO)
        vm->regs[rd] = ld_u8((void *)(vm->bp + offset));
    return 0;
}

static inline int op_LDR_LOCAL_UW_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 4, RACE_READ);
    if (rd != REG_ZERO)
        vm->regs[rd] = ld_u32((void *)(vm->bp + offset));
    return 0;
}

static inline int op_LDR_LOCAL_D_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 8, RACE_READ);
    if (rd != REG_ZERO)
        vm->regs[rd] = *(long long *)(vm->bp + offset);
    return 0;
}

static inline int op_STR_LOCAL_B_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 1, RACE_WRITE);
    *(char *)(vm->bp + offset) = (char)vm->regs[rd];
    return 0;
}

static inline int op_STR_LOCAL_H_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 2, RACE_WRITE);
    *(short *)(vm->bp + offset) = (short)vm->regs[rd];
    return 0;
}

static inline int op_STR_LOCAL_W_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 4, RACE_WRITE);
    *(int *)(vm->bp + offset) = (int)vm->regs[rd];
    return 0;
}

static inline int op_STR_LOCAL_D_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, (void *)(vm->bp + offset), 8, RACE_WRITE);
    *(long long *)(vm->bp + offset) = vm->regs[rd];
    return 0;
}

static inline int op_FLDR_LOCAL_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, vm->bp + offset, 8, RACE_READ);
    cccc_freg_set_f64(vm, rd, *(double *)(vm->bp + offset));
    return 0;
}

static inline int op_FSTR_LOCAL_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, vm->bp + offset, 8, RACE_WRITE);
    *(double *)(vm->bp + offset) = cccc_freg_get_f64(vm, rd);
    return 0;
}

static inline int op_FLDR_LOCAL_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, vm->bp + offset, 4, RACE_READ);
    cccc_freg_set_f32(vm, rd, *(float *)(vm->bp + offset));
    return 0;
}

static inline int op_FSTR_LOCAL_F32_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rd;
    DECODE_R(operands, rd);
    long long offset = cc_read_i64(vm);
    race_access(vm, vm->bp + offset, 4, RACE_WRITE);
    *(float *)(vm->bp + offset) = cccc_freg_get_f32(vm, rd);
    return 0;
}

// [RACECHK] [rs:8|kind:8] [RACECHK_IMM]
static int op_RACECHK_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rs, kind;
    DECODE_RR(operands, rs, kind);
    long long imm = cc_read_i64(vm);
    if (vm->race_on)
        cc_race_check_as(vm, (void *)vm->regs[rs], imm, kind);
    return 0;
}

// [RACEATOM] [rs:8|RaceAtomicOp:8] [RACEATOM_IMM]
static int op_RACEATOM_fn(VirtualMachine *vm) {
    long long operands = cc_read_word(vm);
    int       rs, op;
    DECODE_RR(operands, rs, op);
    long long imm = cc_read_i64(vm);
    if (vm->race_on)
        cc_race_atomic_as(vm, (void *)vm->regs[rs], imm, op);
    return 0;
}

// [RACEFENCE] [order bits:64]
static int op_RACEFENCE_fn(VirtualMachine *vm) {
    long long order_bits = cc_read_i64(vm);
    if (vm->race_on)
        cc_race_fence(vm, (int)order_bits);
    return 0;
}

// Exchange and compare-exchange of an object that no register holds:
// [AXCHGN|ACASN] [order bits:64]. A0 is its address and A3 its size in bytes.

// Swaps the object with the value at A1.
static int op_AXCHGN_fn(VirtualMachine *vm) {
    long long orders = cc_read_i64(vm);
    char  *obj = (char *)vm->regs[REG_A0];
    char  *val = (char *)vm->regs[REG_A1];
    size_t sz  = (size_t)vm->regs[REG_A3];
    COMPTIME_CONTAIN_BLOCK(vm, obj, sz, true);
    COMPTIME_CONTAIN_BLOCK(vm, val, sz, true);
    if (__builtin_expect(vm->race_on, 0))
        cc_race_atomic(vm, obj, sz, RACE_RMW,
                       (int)(orders >> RACE_ORDER_SHIFT) & 0xff);
    for (size_t i = 0; i < sz; i++) {
        char old = obj[i];
        obj[i]   = val[i];
        val[i]   = old;
    }
    return 0;
}

// A1 is the expected value's address and A2 the new value's.
static int op_ACASN_fn(VirtualMachine *vm) {
    long long operand = cc_read_i64(vm);
    char  *obj  = (char *)vm->regs[REG_A0];
    char  *exp  = (char *)vm->regs[REG_A1];
    char  *val  = (char *)vm->regs[REG_A2];
    size_t sz   = (size_t)vm->regs[REG_A3];
    size_t step = operand & ATOMIC_HALF_VALUE ? 16 : sz ? sz : 1;
    size_t len  = operand & ATOMIC_HALF_VALUE ? 8 : step;
    COMPTIME_CONTAIN_BLOCK(vm, obj, sz, true);
    COMPTIME_CONTAIN_BLOCK(vm, exp, sz, true);
    COMPTIME_CONTAIN_BLOCK(vm, val, sz, false);
    bool same = true;
    for (size_t i = 0; same && i < sz; i += step)
        same = !memcmp(obj + i, exp + i, len);
    if (__builtin_expect(vm->race_on, 0)) {
        int orders = (int)(operand >> (same ? RACE_ORDER_SHIFT
                                              : RACE_FAIL_ORDER_SHIFT));
        cc_race_atomic(vm, obj, sz, same ? RACE_RMW : RACE_LOAD, orders & 0xf);
        cc_race_access(vm, exp, sz, same ? RACE_READ : RACE_WRITE);
    }
    memmove(same ? obj : exp, same ? val : obj, sz);
    vm->regs[REG_A0] = same;
    return 0;
}

// The check opcodes (XS in OPS_X) the dispatch loop reaches through its single
// `op_safety` label. They sit here, beside the handlers they call.
int cc_safety_exec_ops(VirtualMachine *vm, int op) {
    switch (op) {
        case ADDC:  return op_ADDC_fn(vm);
        case SUBC:  return op_SUBC_fn(vm);
        case MULC:  return op_MULC_fn(vm);
        case DIVC:  return op_DIVC_fn(vm);
        case CHKP3: return op_CHKP3_fn(vm);
        case CHKA3: return op_CHKA3_fn(vm);
        case CHKB:  return op_CHKB_fn(vm);
        case CHKBN: return op_CHKBN_fn(vm);
        case CHKD:  return op_CHKD_fn(vm);
        case CHKBS: return op_CHKBS_fn(vm);
        case CHKPA: return op_CHKPA_fn(vm);
        case MARKP: return op_MARKP_fn(vm);
        case RACECHK: return op_RACECHK_fn(vm);
        case RACEATOM: return op_RACEATOM_fn(vm);
        case RACEFENCE: return op_RACEFENCE_fn(vm);
        case AXCHGN: return op_AXCHGN_fn(vm);
        case ACASN: return op_ACASN_fn(vm);
    }
    return cc_safety_exec(vm, op);
}
