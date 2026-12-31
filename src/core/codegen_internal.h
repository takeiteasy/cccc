/*
 CCCC: Comprehensive C Compiler Companion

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

// Shared declarations for the src/codegen_*.c translation units
// split of the former monolithic src/codegen.c). Nothing in here is public
// API; it exists only to let the split files call into each other.
#ifndef CCCC_CODEGEN_INTERNAL_H
#define CCCC_CODEGEN_INTERNAL_H

#include <limits.h>
#include "bytecode.h"
#include "lang.h"
#include "race.h"
#include "vm_runtime.h"

// self-hosting spike: declare_builtin_functions (parse_decl.c) runs
// once per TU and reassigns vm->compiler.builtin_setjmp/longjmp/etc. every
// time -- in a multi-TU program only the LAST-parsed TU's Obj survives in
// that singleton field, so an identity comparison against it silently fails
// for every earlier TU's own setjmp/longjmp call site (codegen_expr.c falls
// through to an ordinary indirect call to an unresolved symbol -- "invalid
// indirect call target" at runtime; serialize_expr.c falls through to an
// ordinary call serialized with the VM-side `long *` parameter type instead
// of the `(void *)`/real-host-name spelling these builtins need). Match by
// name instead: every TU's own registration creates a bodiless, non-local
// Obj with the exact reserved name, so name identity is exactly as precise
// as the old pointer identity but survives which TU's copy the singleton
// field happens to still point to.
static inline bool obj_is_reserved_builtin(Obj *var, const char *name) {
    return var && !var->is_local && !var->is_definition && var->name &&
           !strcmp(var->name, name);
}

// Grow a dynamic patch table by 2x when full (initial capacity 256).
// 'field' is the array pointer member, 'nf' is the count, 'cf' is the cap.
#define PATCH_GROW(vm, field, nf, cf)                                          \
    do {                                                                       \
        if ((vm)->compiler.nf >= (vm)->compiler.cf) {                          \
            int   _nc = (vm)->compiler.cf ? (vm)->compiler.cf * 2 : 256;       \
            void *_p  = realloc((vm)->compiler.field,                          \
                                (size_t)_nc * sizeof(*(vm)->compiler.field));  \
            if (!_p)                                                           \
                error("out of memory growing patch table");                    \
            (vm)->compiler.field = _p;                                         \
            (vm)->compiler.cf    = _nc;                                        \
        }                                                                      \
    } while (0)

// Persistent label map: records every label defined across all functions during
// a single gen() call.  Unlike label_defs[] (per-function, reset each time)
// this map survives until apply_global_relocations() has run, so &&label
// stored in static/global initialisers can be resolved to their text offsets
//. All.L..N names are globally unique (unique_name_counter), so there
// are no cross-function clashes.  Defined in codegen_regalloc.c, used from
// codegen_call.c and codegen_func.c.
typedef struct {
    char *name;
    Pc    offset;
} GlobalLabelEntry;
extern GlobalLabelEntry *global_label_map;
extern int               num_global_labels;
extern int               global_labels_cap;

// Per-block stack tracking vars with __attribute__((cleanup(fn))).
// Shared file-scope state (see note about thread safety). Defined in codegen_addr.c,
// used from codegen_stmt.c and codegen_func.c.
typedef struct CleanupScopeEntry {
    CleanupVar *vars;  // LIFO-ordered cleanup vars for this scope
    struct CleanupScopeEntry *outer;
} CleanupScopeEntry;
extern CleanupScopeEntry *g_cleanup_scope;

// With this few temporaries left, operands wait on the stack. A bit-field stored
// in several pieces needs four, with the safety checks on.
#define TEMP_REG_SPILL_THRESHOLD 4

// Flags that emit checks on the plain address / multiply / add paths. The
// fused indexed and multiply-add opcodes skip those checks, so codegen fuses
// only when none of these is set.
#define CCCC_FUSION_UNSAFE_FLAGS                                               \
    (CCCC_POINTER_CHECKS | CCCC_TYPE_CHECKS | CCCC_OVERFLOW_CHECKS |           \
     CCCC_UNINIT_DETECTION | CCCC_INVALID_ARITH | CCCC_ALIGNMENT_CHECKS)

// Registers of a fused indexed access: base + index * scale + offset.
typedef struct {
    int       base;
    int       index;
    int       scale;
    long long offset;
} IndexedRegs;

// collect_switch_cases saturates its covered-value count here.
#define SWITCH_COVERED_CAP (LONG_MAX / 4)
// The widest jump table a switch gets; a wider one (a huge case range) is
// compared instead.
#define SWITCH_TABLE_MAX_SPAN (1UL << 16)

// One `switch` case's jump-table bookkeeping. Defined/used in
// codegen_emit.c and codegen_stmt.c.
typedef struct {
    Node *node;
    long  begin;
    long  end;
    Pc    table_entry;
    Pc   *patches;
    int   num_patches;
    int   cap_patches;
} SwitchCasePatch;

// Growable list of patch-location program counters. Defined/used in
// codegen_emit.c and codegen_stmt.c.
typedef struct {
    Pc *items;
    int len;
    int cap;
} PatchList;

// Jumps to a slot in *to when `cond`'s truth equals `when`, else falls through.
// Leaves are evaluated into `scratch` (never REG_ZERO).
void gen_branch(VirtualMachine *vm, Node *cond, bool when, int scratch,
                PatchList *to);
// Points every slot at `target`, then empties the list.
void patch_list_resolve(VirtualMachine *vm, PatchList *list, Pc target);

// ========== Cross-file forward declarations ==========
//
// Every function below is used from at least one codegen_*.c file other
// than the one that defines it, so each lost its `static` and gained a
// prototype here. Defining file noted only where not obvious from the name.

bool addr_is_local_frame(VirtualMachine *vm, Node *node);
bool atomic_pointer_checked(VirtualMachine *vm, Node *ptr);
Obj *belongs_to_outer_function(VirtualMachine *vm, Obj *current_fn, Obj *var);
void emit_load_safety_checks(VirtualMachine *vm, Type *ty, int rs_addr,
                             bool dangling_check);
long long static_array_bound(Node *ptr);
void emit_markp(VirtualMachine *vm, int rs_ptr, int rs_base, int origin_type,
                size_t size);
void emit_static_chain_var_addr(VirtualMachine *vm, Obj *current_fn,
                                Obj *owner_fn, Obj *var, int dest_reg);
bool block_capture_needs_mcpy(Type *ty);
bool can_emit_tail_call(VirtualMachine *vm, Node *expr);
bool cast_is_repr_noop(Type *to, Type *from);
bool contains_funcall(Node *node);
bool emit_wide_helper(VirtualMachine *vm, const char *name, int nargs);
bool is_extern_func_name(Node *node, const char *name);
bool is_tagged_atomic(VirtualMachine *vm, Type *ty);
bool is_simple_local_scalar(VirtualMachine *vm, Node *node);
bool is_promoted_local(VirtualMachine *vm, Obj *var);
bool is_fp_promoted_local(VirtualMachine *vm, Obj *var);
int promoted_local_index(VirtualMachine *vm, Obj *var);
int promoted_local_reg(VirtualMachine *vm, Obj *var);
int fp_promoted_local_reg(VirtualMachine *vm, Obj *var);
int promoted_operand_reg(VirtualMachine *vm, Node *n);
bool may_store_to_variable(Node *n);
bool cg_opt_enabled(VirtualMachine *vm);
int prepare_local_promotion(VirtualMachine *vm, Obj *fn, int base_stack_size);
void end_local_promotion(VirtualMachine *vm);
void emit_promoted_read(VirtualMachine *vm, Obj *var, int dest_reg);
void emit_promoted_write(VirtualMachine *vm, Obj *var, int value_reg);
void emit_save_promoted_registers(VirtualMachine *vm);
void emit_restore_promoted_registers(VirtualMachine *vm);
bool is_u64_int(Type *ty);
bool is_wide_bitint(Type *ty);
bool is_zero_size_aggregate(Type *ty);
const char *obj_external_name(Obj *obj);
int alloc_temp_reg(void);
bool is_temp_reg(int reg);
void gen_discarded(VirtualMachine *vm, Node *node, int spare);
bool reserve_temp_reg(int reg);
int assign_stack_offsets(VirtualMachine *vm, Obj *fn);
int ffi_index_for_callee(VirtualMachine *vm, Obj *callee);
int ffi_index_for_obj(VirtualMachine *vm, Obj *obj);
int cc_cdata_index_for_obj(VirtualMachine *vm, Obj *var);
int find_capture_index(Obj *block_fn, Obj *var);
int find_ffi_function(VirtualMachine *vm, const char *name);
void cc_reject_setjmp_address(VirtualMachine *vm, Node *node);
int fop_for_type(Type *ty, int f64_op);
int gen_flonum_arg_to_scratch(VirtualMachine *vm, Node *arg);
int temp_regs_free(void);
long long alloc_wide_bitint_temp(VirtualMachine *vm, int words);
long long gen_atomic_object(VirtualMachine *vm, Node *node, Node *addr,
                            Node *expected, Node *value);
Obj *find_function_definition_for_patch(HashMap *fn_defs, HashMap *static_defs,
                                        Obj *target);
void add_static_function_def(HashMap *static_defs, Obj *fn);
// The oldest Obj of a hot-reload chain: the one whose entry address is
// canonical for every call and function pointer.
Obj *fn_canonical(Obj *fn);
Obj *find_static_link_var(Obj *fn);
int static_link_hop_bytes(VirtualMachine *vm);
Pc emit_addi3(VirtualMachine *vm, int rd, int rs, long long imm);
Pc emit_i64(VirtualMachine *vm, long long val);
Pc emit_jnz3(VirtualMachine *vm, int rs);
Pc emit_jz3(VirtualMachine *vm, int rs);
Pc emit_lda3(VirtualMachine *vm, int rd, long long offset);
Pc emit_ldtls3(VirtualMachine *vm, int rd, long long offset);
Pc emit_lea3(VirtualMachine *vm, int rd, long long offset);
Pc emit_stktag(VirtualMachine *vm, long long offset, long long size,
               int align_log, int scope);
void emit_frame_exit(VirtualMachine *vm);
bool is_union_member_access(Node *node);
void emit_union_share(VirtualMachine *vm, Node *node, int reg);
void emit_chki(VirtualMachine *vm, long long offset);
void emit_marki(VirtualMachine *vm, long long offset);
void emit_mem_shadow(VirtualMachine *vm, int mode);
void emit_scopein(VirtualMachine *vm, int depth);
void emit_scopeout(VirtualMachine *vm, int depth);
// Whether functions get FRMENT after ENT3 (and FRMEXIT on the way out).
static inline bool frame_safety_enabled(VirtualMachine *vm) {
    return (vm->flags & (CCCC_STACK_CANARIES | CCCC_DANGLING_DETECT |
                         CCCC_INVALID_ARITH | CCCC_UNINIT_DETECTION)) != 0;
}
// Slots bp[-1] reserves for the stack canary (0 or 1).
static inline int frame_canary_bias(VirtualMachine *vm) {
    return (vm->flags & CCCC_STACK_CANARIES) ? 1 : 0;
}
// LEA3 for a user local's own storage that honours its over-alignment,
// unlike emit_lea3(var->offset).
Pc emit_lea3_var(VirtualMachine *vm, int rd, Obj *var);
int  pointee_align(Node *ptr);
void emit_lvalue_load(VirtualMachine *vm, Node *n, Type *ty, int rd,
                      int rs_addr, bool check);
void emit_lvalue_store(VirtualMachine *vm, Node *n, Type *ty, int rd_val,
                       int rs_addr, bool check);
void frame_range_add(VirtualMachine *vm, long long offset, long long size);
void frame_range_add_var(VirtualMachine *vm, Obj *var);
void mark_frame_value(VirtualMachine *vm, Node *node);
void gen_deref_operand(VirtualMachine *vm, Node *deref, int dest_reg);
void emit_mark_stack_args(VirtualMachine *vm, Type *func_ty, int count);
static inline void frame_ranges_push(FrameRanges *fr, FrameRange r) {
    if (fr->count == fr->capacity) {
        int   cap = fr->capacity ? fr->capacity * 2 : 32;
        void *at  = realloc(fr->at, (size_t)cap * sizeof *fr->at);
        if (!at)
            error("out of memory");
        fr->at       = at;
        fr->capacity = cap;
    }
    fr->at[fr->count++] = r;
}
// LEA3 at a scratch-pool offset rounded up to 8<<align_log.
Pc emit_lea3_aligned(VirtualMachine *vm, int rd, long long offset,
                     int align_log);
long long alloc_aligned_temp(VirtualMachine *vm, int bytes, int align_log);
int local_align_log(Obj *var);
bool param_slot_holds_pointer(Type *ty);
int align_log_of(int align);
Pc emit_lea3(VirtualMachine *vm, int rd, long long offset);
Pc emit_li3(VirtualMachine *vm, int rd, long long imm);
Pc emit_lta3(VirtualMachine *vm, int rd, long long offset);
Pc emit_ri(VirtualMachine *vm, int op, int rd, long long imm);
Pc emit_rri(VirtualMachine *vm, int op, int rd, int rs, long long imm);
Pc emit_rrrs_i(VirtualMachine *vm, int op, int rd, int base, int index,
               int scale, long long offset);
Pc emit_word_ptr(VirtualMachine *vm);
SwitchCasePatch *collect_switch_cases(Node *node, int *num_cases,
                                      long *min_case, long *max_case,
                                      long *covered_values);
SwitchCasePatch *find_switch_case(SwitchCasePatch *cases, int num_cases,
                                  Node *node);
void add_debug_symbol(VirtualMachine *vm, Obj *var, long long offset,
                      Type *ty, int is_local, Obj *owner_fn, int align_log);
void add_label_patch(char *name, Pc patch_location, bool text_relative);
// Relocates the globals from `prog` up to (not including) `stop`; targets are
// looked up over the whole chain from `prog`.
void apply_global_relocations(VirtualMachine *vm, Obj *prog, Obj *stop);
void apply_var_relocations(VirtualMachine *vm, Obj *var, Obj *prog);
_Noreturn void cc_undefined_error(VirtualMachine *vm, Token *tok,
                                  const char *fmt, const char *name);
void cccc_default_asm_passthru(VirtualMachine *vm, Node *node);
int cc_register_asm_passthru_slot(VirtualMachine *vm, const char *name);
void check_data_capacity(VirtualMachine *vm, long long needed);
void check_tls_capacity(VirtualMachine *vm, size_t needed);
int cc_effective_align(int obj_align, int ty_align);
void define_label(VirtualMachine *vm, char *name);
void emit_bitint_trunc(VirtualMachine *vm, Type *ty, int reg);
int  cc_scalar_ext_code(Type *ty);
void emit_normalize_scalar(VirtualMachine *vm, Type *ty, int reg);
void emit_int32_wrap(VirtualMachine *vm, Type *ty, int reg);
// Signed bit width a checked arithmetic opcode (ADDC etc.) tests for `ty`.
int checked_width(Type *ty);
bool cleanup_var_in_scope(const CleanupScopeEntry *scope, const Obj *var);
void emit_open_cleanups(VirtualMachine *vm, int kept);
void emit_static_link(VirtualMachine *vm, Obj *callee, Token *tok);
void resolve_cleanup_jumps(VirtualMachine *vm, Obj *fn);
void emit_bitfield_load(VirtualMachine *vm, Node *node, int dest, int r_addr,
                        bool dangling_check);
void emit_bitfield_store(VirtualMachine *vm, Node *node, int r_val,
                         int r_addr, bool dangling_check);
void emit_fmov3(VirtualMachine *vm, int rd, int rs);
void emit_fround_f32(VirtualMachine *vm, int rd, int rs);
void emit_frr(VirtualMachine *vm, int op, int rd, int rs1);
void emit_frrr(VirtualMachine *vm, int op, int rd, int rs1, int rs2);
void emit_hmrk(VirtualMachine *vm, int depth);
void emit_hrel(VirtualMachine *vm, int depth);
// With dangling_check false, no pointer check is emitted: the address is a
// compile-time-known bp-relative one (see addr_is_local_frame).
void emit_load_ex(VirtualMachine *vm, Type *ty, int rd, int rs_addr,
                  bool dangling_check);
void emit_load(VirtualMachine *vm, Type *ty, int rd, int rs_addr);
void emit_load_indexed(VirtualMachine *vm, Type *ty, int rd,
                       const IndexedRegs *ix);
void emit_store_indexed(VirtualMachine *vm, Type *ty, int rd_val,
                        const IndexedRegs *ix);
// Evaluates the base and index of `*(base + index * k + c)` into temp
// registers when the access can use a fused indexed opcode; emits nothing and
// returns false otherwise. Release with free_indexed_regs.
bool gen_indexed_regs(VirtualMachine *vm, Node *deref, IndexedRegs *out);
void free_indexed_regs(const IndexedRegs *ix);
// Emits `a * b + c` / `a * K` as one fused opcode when the shape and flags
// allow it.
bool gen_fused_muladd(VirtualMachine *vm, Node *node, int dest_reg);
// `x + K`, `x - K` and compares against a constant as one immediate opcode.
bool gen_imm_operand_op(VirtualMachine *vm, Node *node, int dest_reg);
// An integer expression of constants as one LI3.
bool gen_folded_constant(VirtualMachine *vm, Node *node, int dest_reg);

// Counts of the tables that hold text positions when a function starts, so
// the peephole pass remaps only the entries the function added.
typedef struct {
    int calls, faddrs, srcs, labels;
} PeepMark;
PeepMark cg_peep_mark(VirtualMachine *vm);
void cg_peep_function(VirtualMachine *vm, Obj *fn, PeepMark mark);
void emit_local_load(VirtualMachine *vm, Type *ty, int rd, long long offset);
void emit_local_store(VirtualMachine *vm, Type *ty, int rd_val,
                      long long offset);
void emit_mov3(VirtualMachine *vm, int rd, int rs);
void emit_pop3(VirtualMachine *vm, int rd);
void emit_psh3(VirtualMachine *vm, int rs);
void emit_rr(VirtualMachine *vm, int op, int rd, int rs1);
void emit_rrr(VirtualMachine *vm, int op, int rd, int rs1, int rs2);
void emit_float_to_int(VirtualMachine *vm, Type *from, Type *to, int rd,
                       int rs);
void emit_rrrs(VirtualMachine *vm, int op, int rd, int rs1, int rs2,
               int scale);
void emit_bfi(VirtualMachine *vm, int rd, int rs1, int rs2, int off, int w);
void emit_scope_cleanups(VirtualMachine *vm, CleanupScopeEntry *scope);
void cleanup_range_open(VirtualMachine *vm, Obj *var);
void cleanup_ranges_reopen(VirtualMachine *vm);
void emit_source_location(VirtualMachine *vm, Node *node);
void emit_sparse_switch_tree(VirtualMachine *vm, SwitchCasePatch *cases, int lo,
                             int hi, int r_val, int r_cmp, bool is_unsigned,
                             PatchList *fail_patches);
void emit_store_ex(VirtualMachine *vm, Type *ty, int rd_val, int rs_addr,
                   bool dangling_check);
void emit_store(VirtualMachine *vm, Type *ty, int rd_val, int rs_addr);
void emit_wide_op(VirtualMachine *vm, int op);
void emit_with_arg(VirtualMachine *vm, int instruction, long long arg);
void emit_word(VirtualMachine *vm, InstrWord word);
void emit(VirtualMachine *vm, int instruction);
void free_switch_cases(SwitchCasePatch *cases, int num_cases);
void free_temp_reg(int reg);
void gen_addr(VirtualMachine *vm, Node *node, int dest_reg);
void gen_complex_expr(VirtualMachine *vm, Node *node, int real_reg,
                      int imag_reg);
void gen_cond_expr(VirtualMachine *vm, Node *node, int dest_reg);
int  gen_float_for(VirtualMachine *vm, Node *node, int dest);
void gen_complex_to_scratch(VirtualMachine *vm, Node *node, int *real,
                            int *imag);
void gen_expr(VirtualMachine *vm, Node *node, int dest_reg);
void emit_race_atomic(VirtualMachine *vm, Type *ty, int r_addr,
                      RaceAtomicOp op, int order);
void gen_stmt(VirtualMachine *vm, Node *node);
void epoch_scan_begin(VirtualMachine *vm, Node *body);
void epoch_scan_end(VirtualMachine *vm);
void gen_complex_arg_ptr(VirtualMachine *vm, Node *arg, int addr_reg);
void emit_complex_load(VirtualMachine *vm, Type *ty, int real_reg, int imag_reg,
                       int addr_reg);
void emit_complex_store(VirtualMachine *vm, Type *ty, int real_reg,
                        int imag_reg, int addr_reg);
void gen_wide_bitint_unary(VirtualMachine *vm, Node *node, int dest_reg,
                           const char *helper);
void gen_zero_size_arg(VirtualMachine *vm, Node *arg, int dest_reg);
void mark_temp_reg_used(int reg);
void patch_labels(VirtualMachine *vm);
void reset_labels(void);
void reset_temp_regs(void);

#endif // CCCC_CODEGEN_INTERNAL_H
