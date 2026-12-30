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

#include "codegen_internal.h"
#include "host.h"
#include "parse_internal.h"

// Evaluates `args[0..n)` into `regs[0..n)`. An argument holding a call
// clobbers the registers before it, so those are saved around it.
static void gen_args_to_regs(VirtualMachine *vm, Node **args, int n,
                             const int *regs) {
    for (int i = 0; i < n; i++) {
        bool call = i > 0 && contains_funcall(args[i]);
        if (call)
            for (int j = i - 1; j >= 0; j--)
                emit_psh3(vm, regs[j]);
        gen_expr(vm, args[i], regs[i]);
        if (call)
            for (int j = 0; j < i; j++)
                emit_pop3(vm, regs[j]);
    }
}

// ========== Expression Generation ==========

// Evaluates ops[i] into REG_A0+i, saving the earlier operands on the stack
// around any operand containing a call (calls clobber REG_A0-A7).
static void gen_operands_to_arg_regs(VirtualMachine *vm, Node **ops, int n) {
    reset_temp_regs();
    for (int i = 0; i < n; i++) {
        bool has_call = i > 0 && contains_funcall(ops[i]);
        for (int j = 0; has_call && j < i; j++)
            emit_psh3(vm, REG_A0 + j);
        gen_expr(vm, ops[i], REG_A0 + i);
        for (int j = i - 1; has_call && j >= 0; j--)
            emit_pop3(vm, REG_A0 + j);
    }
}

// An integer type as IOVFL reads it.
#define IOVFL_TYPE(ty)                                                         \
    ((long long)(cc_int_width(ty) - 1) << 1 | ((ty)->is_unsigned ? 1 : 0))

// The low `width` bits. `1ULL << 64` is undefined.
static long long low_bits(int width) {
    return width >= 64 ? -1LL : (long long)((1ULL << width) - 1);
}

// Under -fthread-safety, checks the memory location holding bit-field `node`,
// `at` bytes before r_addr: the bytes it shares with adjacent bit-fields, up to
// the nearest ordinary members. `covers` accesses at r_addr follow.
static void emit_bitfield_race_check(VirtualMachine *vm, const Node *node,
                                     int at, int r_addr, int kind,
                                     int covers) {
    if (!(vm->flags & CCCC_THREAD_SAFETY))
        return;
    const Type   *ty  = node->lhs->ty;
    const Member *mem = node->member;
    int from          = mem->bit_offset / 8, to = bitfield_span(mem);
    int first = 0, last = mem->is_tight ? to : mem->ty->size;
    if (mem->is_tight && ty->kind == TY_STRUCT) {
        first = -mem->offset;
        last  = ty->size - mem->offset;
    }
    for (const Member *m = type_agg(ty)->members; m; m = m->next) {
        if (m->is_bitfield && m->bit_width)
            continue;
        int start = m->offset - mem->offset;
        int end   = start + (m->is_bitfield ? 0 : m->ty->size);
        if (start >= to && start < last)
            last = start;
        if (end <= from && end > first)
            first = end;
    }
    emit_rri(vm, RACECHK, r_addr, kind,
             RACECHK_IMM(first - at, last - first, covers));
}

// Bit-field `node`, whose container is at r_addr, is accessed in pieces: the
// container itself, or for a tight one the 8, 4, 2 and 1 byte runs its bytes
// split into. Steps r_addr to the next piece, and back after the last.
typedef struct {
    Type *ty;       // unsigned, of the piece's size
    int   at;       // its byte in the container
    int   lo, hi;   // the field's bits in it
} BitfieldPiece;

static Type *piece_type(int size) {
    return size >= 8   ? ty_ulong
           : size >= 4 ? ty_uint
           : size >= 2 ? ty_ushort
                       : ty_uchar;
}

static bool next_bitfield_piece(VirtualMachine *vm, const Member *mem,
                                int r_addr, BitfieldPiece *p) {
    int at = p->ty ? p->at + p->ty->size : 0;
    if (!mem->is_tight) {
        // Storing a _BitInt would clear the container's bits above its width.
        Type *ty = mem->ty->kind == TY_BITINT ? piece_type(mem->ty->size)
                                              : mem->ty;
        *p = (BitfieldPiece){ty, at, mem->bit_offset,
                             mem->bit_offset + mem->bit_width};
        return !at;
    }
    int step = at - p->at, left = bitfield_span(mem) - at;
    if (left <= 0) {
        if (p->at)
            emit_rri(vm, ADDI3, r_addr, r_addr, -p->at);
        return false;
    }
    if (step)
        emit_rri(vm, ADDI3, r_addr, r_addr, step);
    Type *ty = piece_type(left);
    int   lo = mem->bit_offset - at * 8, hi = lo + mem->bit_width;
    *p = (BitfieldPiece){ty, at, lo > 0 ? lo : 0,
                         hi < ty->size * 8 ? hi : ty->size * 8};
    return true;
}

// Reduces `reg` to the value of the field `mem` whose bits start at `shift`.
static void emit_bitfield_value(VirtualMachine *vm, Member *mem, int reg,
                                int shift) {
    if (bitfield_is_unsigned(mem->ty)) {
        if (shift > 0)
            emit_rri(vm, SHRI3, reg, reg, shift);
        emit_rri(vm, ANDI3, reg, reg, low_bits(mem->bit_width));
    } else {
        emit_rri(vm, SHLI3, reg, reg, 64 - mem->bit_width - shift);
        emit_rri(vm, SHRI3, reg, reg, 64 - mem->bit_width); // keeps the sign
    }
}

// Loads the bit-field `node` names, whose container is at r_addr, into dest,
// sign- or zero-extended per the declared type. Narrow (<= 64-bit) fields only.
void emit_bitfield_load(VirtualMachine *vm, Node *node, int dest, int r_addr,
                        bool dangling_check) {
    Member       *mem   = node->member;
    int           shift = mem->bit_offset;
    BitfieldPiece p     = {0};
    if (!mem->is_tight || !(bitfield_span(mem) & (bitfield_span(mem) - 1))) {
        next_bitfield_piece(vm, mem, r_addr, &p);
        emit_bitfield_race_check(vm, node, 0, r_addr, RACE_READ, 1);
        emit_lvalue_load(vm, node, p.ty, dest, r_addr, dangling_check);
    } else {
        // r_addr may be dest, and neither need be an allocated register.
        bool own_addr = reserve_temp_reg(r_addr);
        bool own_dest = reserve_temp_reg(dest);
        int  r_all    = dest == r_addr ? alloc_temp_reg() : dest;
        int  r_piece  = alloc_temp_reg();
        shift = 0;
        while (next_bitfield_piece(vm, mem, r_addr, &p)) {
            int rd = p.at ? r_piece : r_all;
            emit_bitfield_race_check(vm, node, p.at, r_addr, RACE_READ, 1);
            emit_lvalue_load(vm, node, p.ty, rd, r_addr, dangling_check);
            if (!p.at && p.lo) {
                emit_rri(vm, USHRI3, rd, rd, p.lo);
            } else if (p.at) {
                emit_rri(vm, SHLI3, rd, rd, p.at * 8 - mem->bit_offset);
                emit_rrr(vm, OR3, r_all, r_all, rd);
            }
        }
        free_temp_reg(r_piece);
        if (r_all != dest) {
            emit_mov3(vm, dest, r_all);
            free_temp_reg(r_all);
        }
        if (own_addr)
            free_temp_reg(r_addr);
        if (own_dest)
            free_temp_reg(dest);
    }

    emit_bitfield_value(vm, mem, dest, shift);
}

// Replaces the `width` bits of r_into from bit `at` with those of r_val from
// bit `from`.
static void emit_insert_bits(VirtualMachine *vm, int r_into, int at, int r_val,
                             int from, int width) {
    bool opt = cg_opt_enabled(vm);
    if (opt && !from) {
        emit_bfi(vm, r_into, r_into, r_val, at, width);
        return;
    }
    int r_new = alloc_temp_reg();
    if (from)
        emit_rri(vm, SHRI3, r_new, r_val, from);
    else
        emit_mov3(vm, r_new, r_val);
    if (opt) {
        emit_bfi(vm, r_into, r_into, r_new, at, width);
        free_temp_reg(r_new);
        return;
    }
    long long mask = low_bits(width);
    emit_rri(vm, ANDI3, r_into, r_into,
             (long long)~((unsigned long long)mask << at));
    emit_rri(vm, ANDI3, r_new, r_new, mask);
    if (at > 0)
        emit_rri(vm, SHLI3, r_new, r_new, at);
    emit_rrr(vm, OR3, r_into, r_into, r_new);
    free_temp_reg(r_new);
}

// Stores the low bit_width bits of r_val in the bit-field `node` names, whose
// container is at r_addr. Narrow (<= 64-bit) fields only.
void emit_bitfield_store(VirtualMachine *vm, Node *node, int r_val,
                         int r_addr, bool dangling_check) {
    Member       *mem         = node->member;
    int           r_container = alloc_temp_reg();
    BitfieldPiece p           = {0};
    while (next_bitfield_piece(vm, mem, r_addr, &p)) {
        int width = p.hi - p.lo, r_from = r_val;
        int from  = p.at ? p.at * 8 - mem->bit_offset : 0;
        // A piece the field fills is only written.
        bool whole = mem->is_tight && width == p.ty->size * 8;
        emit_bitfield_race_check(vm, node, p.at, r_addr, RACE_WRITE,
                                 whole ? 1 : 2);
        if (!whole) {
            emit_lvalue_load(vm, node, p.ty, r_container, r_addr,
                             dangling_check);
            emit_insert_bits(vm, r_container, p.lo, r_val, from, width);
            r_from = r_container;
        } else if (from) {
            emit_rri(vm, SHRI3, r_container, r_val, from);
            r_from = r_container;
        }
        emit_lvalue_store(vm, node, p.ty, r_from, r_addr, dangling_check);
    }
    free_temp_reg(r_container);
}

// An atomic's memory orders, for its opcode's operand.
static long long order_bits(VirtualMachine *vm, const Node *node) {
    if (!(vm->flags & CCCC_THREAD_SAFETY))
        return 0;
    return (long long)node->atomic_mo << RACE_ORDER_SHIFT |
           (long long)node->atomic_mo_fail << RACE_FAIL_ORDER_SHIFT;
}

// Stores the value of `value`, a `ty`, in the frame at `offset`.
static void gen_value_to_frame(VirtualMachine *vm, Node *value, Type *ty,
                               long long offset) {
    int r_addr = alloc_temp_reg();
    mark_temp_reg_used(r_addr);
    int r_val = alloc_temp_reg();
    if (is_complex(ty)) {
        int r_imag = alloc_temp_reg();
        gen_complex_expr(vm, value, r_val, r_imag);
        mark_temp_reg_used(r_val);
        mark_temp_reg_used(r_imag);
        emit_lea3(vm, r_addr, offset);
        emit_complex_store(vm, ty, r_val, r_imag, r_addr);
        free_temp_reg(r_imag);
    } else {
        gen_expr(vm, value, r_val);
        mark_temp_reg_used(r_val);
        emit_lea3(vm, r_addr, offset);
        if (is_struct_or_union(ty)) {
            emit_mov3(vm, REG_A0, r_addr);
            emit_mov3(vm, REG_A1, r_val);
            emit_li3(vm, REG_A2, ty->size);
            emit(vm, MCPY);
            emit_mem_shadow(vm, CHKT3_MODE_MCPY);
        } else {
            emit_store_ex(vm, ty, r_val, r_addr, false);
        }
    }
    free_temp_reg(r_val);
    free_temp_reg(r_addr);
}

// Exchange, or compare-exchange when `expected` is given, on an object that no
// register holds. Returns the frame offset of the new value, which an exchange
// replaces with the old one.
long long gen_atomic_object(VirtualMachine *vm, Node *node, Node *addr,
                            Node *expected, Node *value) {
    Type *ty = unqualified(vm, addr->ty->base);
    if (ty->is_vector || ty->kind == TY_VOID || ty->size < 0)
        error_tok(vm, node->tok, "atomic operation on an unsupported type");
    reset_temp_regs();
    gen_expr(vm, addr, REG_A0);
    emit_psh3(vm, REG_A0);
    if (expected) {
        gen_expr(vm, expected, REG_A0);
        emit_psh3(vm, REG_A0);
    }
    long long offset = alloc_wide_bitint_temp(vm, (ty->size + 7) / 8);
    gen_value_to_frame(vm, value, ty, offset);
    if (expected)
        emit_pop3(vm, REG_A1);
    emit_pop3(vm, REG_A0);
    for (int i = 0; i < (expected ? 2 : 1); i++) {
        if (atomic_pointer_checked(vm, i ? expected : addr))
            emit_rr(vm, CHKP3, REG_A0 + i, 0);
        if (vm->flags & CCCC_BOUNDS_CHECKS)
            emit_rri(vm, CHKD, REG_A0 + i, 0, (long long)ty->size);
    }
    emit_lea3(vm, expected ? REG_A2 : REG_A1, offset);
    emit_li3(vm, REG_A3, ty->size);
    Type *part = is_complex(ty) ? ty->base : ty;
    bool  half = part && part->kind == TY_LDOUBLE && part->size == 16;
    emit_with_arg(vm, expected ? ACASN : AXCHGN,
                  order_bits(vm, node) | (half ? ATOMIC_HALF_VALUE : 0));
    return offset;
}

// A _Float16 is its bit pattern in an integer register; add_type lowers every
// arithmetic use to float casts, so an operand of any of these kinds is a bug.
static bool float16_operand_leaked(const Node *node) {
    switch (node->kind) {
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_NEG:
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
        case ND_NOT:
        case ND_LOGAND:
        case ND_LOGOR:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_BITNOT:
        case ND_SHL:
        case ND_SHR:
            return (node->lhs && is_float16(node->lhs->ty)) ||
                   (node->rhs && is_float16(node->rhs->ty));
        default:
            return false;
    }
}

// Generate code for expression, result in dest_reg (integer) or dest_freg
// (float)
// A host function takes a transparent union as its first member.
static void pass_first_union_members(VirtualMachine *vm, Node *call) {
    if (call->lhs->kind != ND_VAR || !call->lhs->var->is_function ||
        ffi_index_for_callee(vm, call->lhs->var) < 0 || !call->func_ty)
        return;
    Type *param = call->func_ty->params;
    for (Node **a = &call->args; *a && param;
         a = &(*a)->next, param = param->next) {
        if (!param->is_transparent_union || (*a)->ty->kind != TY_UNION)
            continue;
        Node *member   = new_unary(vm, ND_MEMBER, *a, (*a)->tok);
        member->member = type_agg(param)->members;
        member->ty     = member->member->ty;
        member->next   = (*a)->next;
        (*a)->next     = NULL;
        *a             = member;
    }
}

// Whether another local ends where `var` starts, so that `var`'s address is also
// a valid one-past-the-end pointer into that local.
static bool shares_base(VirtualMachine *vm, Obj *var) {
    long long base = var->offset * 8LL;
    for (Obj *v = obj_fn(vm->compiler.current_fn)->locals; v; v = v->next) {
        if (v == var || v->offset >= var->offset || !v->ty ||
            !(v->addr_taken || v->ty->kind == TY_ARRAY))
            continue;
        if (v->offset * 8LL + v->ty->size == base || local_align_log(v) ||
            local_align_log(var))
            return true;
    }
    return false;
}

static void gen_expr_value(VirtualMachine *vm, Node *node, int dest_reg) {
    if (!node) {
        error("codegen: null expression node");
    }
    if (float16_operand_leaked(node))
        error("internal error: a _Float16 operand reached integer codegen");
    if (is_dependent(node->ty) && node->kind != ND_MACRO_CALL)
        error("internal error: an expression was not retyped after comptime "
              "expansion");

    // A complex-returning call comes back as a return-buffer address in an
    // integer register; gen_complex_expr loads it.
    if (is_complex(node->ty) && node->kind != ND_FUNCALL &&
        node->kind != ND_BLOCK_CALL) {
        int imag_reg = (dest_reg == FREG_A5) ? FREG_A4 : FREG_A5;
        gen_complex_expr(vm, node, dest_reg == REG_ZERO ? FREG_A0 : dest_reg,
                         imag_reg);
        return;
    }

    if (gen_folded_constant(vm, node, dest_reg))
        return;

    // REG_ZERO (a discarded-value expression -- `*p;`, `(void)*p`,
    // a comma-operator LHS) is hardwired to 0 and discards writes. The
    // ND_DEREF/ND_MEMBER/ND_VAR cases below use dest_reg as scratch for the address
    // before loading through it, so a REG_ZERO dest silently turns every such
    // load into a read from address 0. Integer loads only look harmless
    // because op_LDR_*_fn skips the load when rd == REG_ZERO; FLDR/FLDR_F32
    // have no such guard and segfault. Routing through a real temp also
    // makes the discarded-deref safety checks meaningful again -- they were
    // being run against address 0.
    if (dest_reg == REG_ZERO &&
        (node->kind == ND_DEREF || node->kind == ND_MEMBER)) {
        int tmp = alloc_temp_reg();
        gen_expr(vm, node, tmp);
        free_temp_reg(tmp);
        return;
    }
    bool discarded = dest_reg == REG_ZERO;
    if (discarded && node->kind == ND_VAR && !node->var->is_function) {
        dest_reg = alloc_temp_reg();
        free_temp_reg(dest_reg); // nothing reads it
    }

    switch (node->kind) {
        case ND_NULL_EXPR:
            return;

        case ND_UNREACHABLE:
            emit(vm, BTRAP);
            return;

        case ND_NUM:
            if (is_float16(node->ty)) {
                if (dest_reg != REG_ZERO)
                    emit_li3(vm, dest_reg,
                             cccc_f16_from_double(node_lit(node)->fval));
            } else if (is_flonum(node->ty)) {
                long long offset   = vm->data_ptr - vm->data_seg;
                offset             = (offset + 7) & ~7; // Align
                vm->data_ptr       = vm->data_seg + offset;
                long long lit_size = (node->ty->kind == TY_FLOAT)
                                         ? sizeof(float)
                                         : sizeof(double);
                check_data_capacity(vm, offset + lit_size);
                bool snan = node_lit(node)->snan;
                if (node->ty->kind == TY_FLOAT) {
                    uint32_t bits = 0x7FA00000u;
                    if (snan)
                        memcpy(vm->data_ptr, &bits, sizeof bits);
                    else
                        *(float *)vm->data_ptr = (float)node_lit(node)->fval;
                    vm->data_ptr += sizeof(float);
                } else {
                    uint64_t bits = 0x7FF4000000000000ull;
                    if (snan)
                        memcpy(vm->data_ptr, &bits, sizeof bits);
                    else
                        *(double *)vm->data_ptr = node_lit(node)->fval;
                    vm->data_ptr += sizeof(double);
                }

                int temp = alloc_temp_reg();
                emit_lda3(vm, temp, offset);
                emit_rr(vm, node->ty->kind == TY_FLOAT ? FLDR_F32 : FLDR,
                        dest_reg, temp);
                free_temp_reg(temp);
            } else if (is_wide_bitint(node->ty)) {
                // wb/uwb literal wider than 64 bits: materialize at runtime via
                // __cccc_bitint_from_str, reading the full-precision digit text
                // (captured by the tokenizer) from the data segment.
                if (!node_lit(node)->wide_digits)
                    error_tok(vm, node->tok,
                              "internal error: wide _BitInt literal missing "
                              "digit text");

                size_t    digit_len = strlen(node_lit(node)->wide_digits);
                long long offset    = vm->data_ptr - vm->data_seg;
                offset              = (offset + 7) & ~7; // Align
                vm->data_ptr        = vm->data_seg + offset;
                check_data_capacity(vm, offset + (long long)digit_len + 1);
                memcpy(vm->data_ptr, node_lit(node)->wide_digits,
                       digit_len + 1);
                vm->data_ptr += digit_len + 1;

                int str_addr  = alloc_temp_reg();
                emit_lda3(vm, str_addr, offset);

                int       words      = node->ty->size / 8;
                long long dst_offset = alloc_wide_bitint_temp(vm, words);

                emit_lea3(vm, REG_A0, dst_offset);
                emit_mov3(vm, REG_A1, str_addr);
                emit_li3(vm, REG_A2, node_lit(node)->wide_base);
                emit_li3(vm, REG_A3, words);
                emit_li3(vm, REG_A4, node->ty->bit_width);
                emit_wide_helper(vm, "__cccc_bitint_from_str", 5);
                free_temp_reg(str_addr);

                emit_lea3(vm, dest_reg, dst_offset);
            } else {
                emit_li3(vm, dest_reg, node->val);
            }
            return;

        case ND_COMPLEX:
            if (node->val == 1 || node->val == 2) {
                int imag_reg = (dest_reg == FREG_A7) ? FREG_A6 : FREG_A7;
                gen_complex_expr(vm, node->lhs, dest_reg, imag_reg);
                if (node->val == 2)
                    emit_fmov3(vm, dest_reg, imag_reg);
                if (node->ty->kind == TY_FLOAT)
                    emit_fround_f32(vm, dest_reg, dest_reg);
                return;
            }
            error_tok(vm, node->tok, "unsupported non-complex projection");

        case ND_VAR:
            if (node->var->is_function) {
                cc_reject_setjmp_address(vm, node);
                if (discarded && node->var->is_nested)
                    return;
                cc_reject_nested_value(vm, node->var, node->tok);
                // Function name used as value - function-to-pointer decay
                // Emit LTA3 with placeholder, patch later
                Pc addr_loc = emit_lta3(vm, dest_reg, 0); // Placeholder

                // Record patch location for later resolution
                PATCH_GROW(vm, func_addr_patches, num_func_addr_patches,
                           func_addr_patches_cap);
                vm->compiler
                    .func_addr_patches[vm->compiler.num_func_addr_patches]
                    .location = addr_loc;
                vm->compiler
                    .func_addr_patches[vm->compiler.num_func_addr_patches]
                    .function = node->var;
                vm->compiler
                    .func_addr_patches[vm->compiler.num_func_addr_patches]
                    .tok = node->tok;
                vm->compiler.num_func_addr_patches++;
            } else {
                // An address-taken local may be written through a pointer, which
                // never marks it; track only the ones assigned by name. A
                // dropped value, `(void)x;`, is not a use.
                if (!discarded && (vm->flags & CCCC_UNINIT_DETECTION) && node->var->is_local &&
                    !node->var->is_param && node->var->ty &&
                    node->var->ty->kind != TY_ARRAY &&
                    node->var->ty->kind != TY_STRUCT &&
                    node->var->ty->kind != TY_UNION &&
                    !is_wide_bitint(node->var->ty) &&
                    !is_decimal(node->var->ty) && !node->var->addr_taken &&
                    !node->var->is_captured && !node->var->is_block_var)
                    emit_chki(vm, node->var->offset);
                if (is_promoted_local(vm, node->var) ||
                    is_fp_promoted_local(vm, node->var)) {
                    emit_promoted_read(vm, node->var, dest_reg);
                    return;
                }
                // Fused local load: skip the LEA3+LDR two-step for simple
                // locals
                if (is_simple_local_scalar(vm, node)) {
                    emit_local_load(vm, node->ty, dest_reg, node->var->offset);
                } else if (is_flonum(node->ty)) {
                    // For float types, FREG_A0-A7 have the same raw numbers as
                    // REG_A0-A7. Use a temp register to avoid clobbering int
                    // regs.
                    int r_addr = alloc_temp_reg();
                    gen_addr(vm, node, r_addr);
                    emit_load_ex(vm, node->ty, dest_reg, r_addr,
                                 !addr_is_local_frame(vm, node));
                    free_temp_reg(r_addr);
                } else {
                    gen_addr(vm, node, dest_reg);
                    // For scalars, load the value (a wide _BitInt stays as
                    // address)
                    if (node->ty->kind != TY_ARRAY &&
                        node->ty->kind != TY_STRUCT &&
                        node->ty->kind != TY_UNION &&
                        !is_wide_bitint(node->ty)) {
                        emit_load_ex(vm, node->ty, dest_reg, dest_reg,
                                     !addr_is_local_frame(vm, node));
                    }
                }
            }
            return;

        case ND_DEREF: {
            IndexedRegs ix;
            if (gen_indexed_regs(vm, node, &ix)) {
                emit_load_indexed(vm, node->ty, dest_reg, &ix);
                free_indexed_regs(&ix);
                return;
            }
            gen_addr(vm, node, dest_reg);
            // TY_FUNC: dereferencing a function pointer is a no-op in C — *f
            // and f are interchangeable when f has pointer-to-function type. Do
            // not emit a data load; the register already holds the callable
            // address.
            //
            // TY_VLA: a deref that *yields* a VLA sub-object (the inner
            // row of `v[i]` in a multi-dimensional VLA, e.g. `int v[n][m]`) is
            // address-based, same as TY_ARRAY -- the just-computed row address
            // IS the value. This is the opposite rule from ND_VAR/TY_VLA below
            // (a VLA *local*'s own frame slot holds an alloca'd pointer that
            // must be loaded) -- do not "fix" that asymmetry, it is correct:
            // a VLA variable is a pointer-in-a-slot, but a VLA sub-object
            // reached by pointer arithmetic is not.
            if (node->ty->kind != TY_ARRAY && node->ty->kind != TY_STRUCT &&
                node->ty->kind != TY_UNION && node->ty->kind != TY_FUNC &&
                node->ty->kind != TY_VLA && !is_wide_bitint(node->ty)) {
                emit_lvalue_load(vm, node, node->ty, dest_reg, dest_reg,
                                 !addr_is_local_frame(vm, node));
            }
            return;
        }

        case ND_ADDR:
            // for a VLA operand the array's base address IS its value,
            // not the address of the thing holding it. A VLA *variable*'s frame
            // slot holds the alloca'd data pointer -- gen_addr's ND_VAR case
            // would hand back the slot's own address (wrong: `(*p)[i]` through
            // `int (*p)[n] = &v` would read the slot, not the data). A VLA
            // sub-object reached by pointer arithmetic (`&v[1]` in a
            // multi-dimensional VLA) is already address-based, so gen_expr and
            // gen_addr agree there and this early-out is a no-op for it.
            // Routing through gen_expr (rather than special-casing gen_addr's
            // ND_VAR) picks up all three of its slot-address branches -- normal
            // local, block capture, outer-function static chain -- for free.
            if (node->lhs->ty && node->lhs->ty->kind == TY_VLA) {
                gen_expr(vm, node->lhs, dest_reg);
                return;
            }
            if (node->lhs->kind == ND_DEREF && !node->is_rmw_temp_addr)
                node->lhs->no_deref_access = true;
            gen_addr(vm, node->lhs, dest_reg);
            // Track an explicit `&local` for --safety=provenance.
            if (node->lhs->kind == ND_VAR && node->lhs->var->is_local &&
                !node->lhs->var->is_block_var && !node->rmw_addr_feeds_temp &&
                (vm->flags & CCCC_PROVENANCE_TRACK)) {
                size_t var_size =
                    node->lhs->var->ty ? node->lhs->var->ty->size : 8;
                emit_markp(vm, dest_reg, dest_reg,
                           1 /* STACK */ | (shares_base(vm, node->lhs->var)
                                                ? MARKP_SHARED_BASE
                                                : 0),
                           var_size);
                vm->compiler.frame_needs_epoch = true;
            }
            return;

        case ND_NEG:
            if (is_wide_bitint(node->ty)) {
                gen_wide_bitint_unary(vm, node, dest_reg, "__cccc_bitint_neg");
                return;
            }
            gen_expr(vm, node->lhs, dest_reg);
            if (is_flonum(node->ty)) {
                emit_frr(vm, fop_for_type(node->ty, FNEG3), dest_reg, dest_reg);
            } else if ((vm->flags & CCCC_OVERFLOW_CHECKS) &&
                       !node->ty->is_unsigned && !node->ty->base) {
                emit_rrrs(vm, SUBC, dest_reg, REG_ZERO, dest_reg,
                          checked_width(node->ty));
            } else {
                emit_rr(vm, NEG3, dest_reg, dest_reg);
                emit_int32_wrap(vm, node->ty, dest_reg);
                if (node->ty->kind == TY_BITINT)
                    emit_bitint_trunc(vm, node->ty, dest_reg);
            }
            return;

        case ND_NOT:
            if (node->lhs &&
                (is_wide_bitint(node->lhs->ty) || is_flonum(node->lhs->ty) ||
                 is_complex(node->lhs->ty))) {
                gen_cond_expr(vm, node->lhs, dest_reg); // 0/1
                emit_rr(vm, NOT3, dest_reg, dest_reg);  // logical negate of 0/1
                return;
            }
            gen_expr(vm, node->lhs, dest_reg);
            emit_rr(vm, NOT3, dest_reg, dest_reg);
            return;

        case ND_BITNOT:
            if (is_wide_bitint(node->ty)) {
                gen_wide_bitint_unary(vm, node, dest_reg, "__cccc_bitint_not");
                return;
            }
            gen_expr(vm, node->lhs, dest_reg);
            emit_rr(vm, BNOT3, dest_reg, dest_reg);
            emit_int32_wrap(vm, node->ty, dest_reg);
            if (node->ty->kind == TY_BITINT)
                emit_bitint_trunc(vm, node->ty, dest_reg);
            return;

        // Binary arithmetic operations
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_SHL:
        case ND_SHR:
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE: {
            if (dest_reg >= REG_A0 && dest_reg <= REG_A7 &&
                !is_flonum(node->ty) && is_flonum(node->lhs->ty)) {
                int r = gen_float_for(vm, node, dest_reg);
                emit_mov3(vm, dest_reg, r);
                free_temp_reg(r);
                return;
            }
            if (is_complex(node->lhs->ty) || is_complex(node->rhs->ty)) {
                if (node->kind != ND_EQ && node->kind != ND_NE)
                    error_tok(vm, node->tok, "unsupported complex comparison");

                int ar, ai, br, bi;
                gen_complex_to_scratch(vm, node->lhs, &ar, &ai);
                bool      call = contains_funcall(node->rhs);
                long long kept = call ? alloc_wide_bitint_temp(vm, 4) : 0;
                if (call) {
                    int r_kept = alloc_temp_reg();
                    emit_lea3(vm, r_kept, kept);
                    emit_complex_store(vm, node->lhs->ty, ar, ai, r_kept);
                    free_temp_reg(r_kept);
                }
                gen_complex_to_scratch(vm, node->rhs, &br, &bi);
                if (call) {
                    int r_kept = alloc_temp_reg();
                    mark_temp_reg_used(ar);
                    mark_temp_reg_used(ai);
                    emit_lea3(vm, r_kept, kept);
                    emit_complex_load(vm, node->lhs->ty, ar, ai, r_kept);
                    free_temp_reg(r_kept);
                }

                // The results go in the integer halves of the same numbers.
                int feq = fop_for_type(node->lhs->ty->base, FEQ3);
                emit_frrr(vm, feq, ar, ar, br);
                emit_frrr(vm, feq, ai, ai, bi);
                emit_rrr(vm, AND3, dest_reg, ar, ai);
                if (node->kind == ND_NE)
                    emit_rr(vm, NOT3, dest_reg, dest_reg);
                free_temp_reg(ar);
                free_temp_reg(ai);
                free_temp_reg(br);
                free_temp_reg(bi);
                return;
            }

            if (gen_fused_muladd(vm, node, dest_reg))
                return;
            if (gen_imm_operand_op(vm, node, dest_reg))
                return;

            // Check if RHS contains a function call - if so, we need to save
            // LHS because function calls clobber caller-saved temp registers
            bool rhs_has_call = contains_funcall(node->rhs);

            // Evaluate LHS first, then allocate r_rhs. gen_expr frees all temps
            // before returning, so the pool is empty after LHS completes. This
            // keeps peak usage at O(1) per level instead of O(chain-depth),
            // fixing register exhaustion on long left-associative chains
            //.
            if (is_flonum(node->lhs->ty)) {
                // Float operations
                gen_expr(vm, node->lhs,
                         dest_reg); // LHS goes directly to dest (float reg)

                // LHS might contain a function call which resets temp regs.
                // Re-mark dest_reg as used so r_rhs allocation doesn't clobber
                // it.
                mark_temp_reg_used(dest_reg);

                // Operands fed to the final float op, and the temp to release
                // after. Fast path: LHS stays in dest_reg (float), RHS goes to
                // a fresh float temp. Spill path: under register
                // pressure, save the LHS float bits to the stack and reuse
                // dest_reg for the RHS so no temp stays live across the RHS
                // recursion. PSH3/POP3 operate on integer regs, so the bits go
                // through FR2R/R2FR (same idiom as the rhs_has_call branch
                // below).
                int r_lhs_op, r_rhs_op, r_free;
                if (temp_regs_free() <= TEMP_REG_SPILL_THRESHOLD) {
                    int r_tmp = alloc_temp_reg();
                    emit_rr(vm, fop_for_type(node->lhs->ty, FR2R), r_tmp,
                            dest_reg);    // LHS float bits -> int reg
                    emit_psh3(vm, r_tmp); // save LHS on the stack
                    free_temp_reg(
                        r_tmp);         // nothing held across the RHS recursion
                    gen_expr(vm, node->rhs,
                             dest_reg); // RHS reuses dest; pool free
                    r_free = alloc_temp_reg();
                    emit_pop3(vm, r_free); // reload LHS bits into int reg
                    emit_rr(vm, fop_for_type(node->lhs->ty, R2FR), r_free,
                            r_free);       // int bits -> float reg (in place)
                    r_lhs_op = r_free;
                    r_rhs_op = dest_reg;
                } else {
                    int r_rhs = alloc_temp_reg();
                    if (rhs_has_call) {
                        // For floats: convert to int, push to stack, evaluate
                        // RHS, pop, convert back. dest_reg is FREG_*, so we use
                        // FR2R to move bits to an int temp.
                        int r_temp = alloc_temp_reg();
                        emit_rr(vm, fop_for_type(node->lhs->ty, FR2R), r_temp,
                                dest_reg);     // Float bits -> int reg
                        emit_psh3(vm, r_temp); // Push int reg to stack
                        gen_expr(vm, node->rhs,
                                 r_rhs);       // Evaluate RHS (may clobber all)
                        emit_pop3(vm, r_temp); // Pop saved bits into int reg
                        emit_rr(vm, fop_for_type(node->lhs->ty, R2FR), dest_reg,
                                r_temp);       // Int bits -> float reg
                        free_temp_reg(r_temp);
                    } else {
                        gen_expr(vm, node->rhs, r_rhs);
                    }
                    r_lhs_op = dest_reg;
                    r_rhs_op = r_rhs;
                    r_free   = r_rhs;
                }

                int fop;
                switch (node->kind) {
                    case ND_ADD:
                        fop = FADD3;
                        break;
                    case ND_SUB:
                        fop = FSUB3;
                        break;
                    case ND_MUL:
                        fop = FMUL3;
                        break;
                    case ND_DIV:
                        fop = FDIV3;
                        break;
                    case ND_EQ:
                        fop = FEQ3;
                        break;
                    case ND_NE:
                        fop = FNE3;
                        break;
                    case ND_LT:
                        fop = FLT3;
                        break;
                    case ND_LE:
                        fop = FLE3;
                        break;
                    default:
                        error("unsupported float op");
                }
                emit_frrr(vm, fop_for_type(node->lhs->ty, fop), dest_reg,
                          r_lhs_op, r_rhs_op);
                free_temp_reg(r_free);
            } else if (is_wide_bitint(node->lhs->ty) ||
                       is_wide_bitint(node->ty)) {
                // Wide _BitInt operations: delegate to runtime helpers.
                // LHS and RHS are wide → each gen_expr returns an address.
                // Comparison result is scalar; arithmetic result is wide.
                Type *operand_ty = node->lhs->ty;
                bool  wide_op    = is_wide_bitint(operand_ty);

                // dest_reg may be REG_ZERO (a discarded-value expression
                // statement, e.g. `(void)(a+b);`), which always reads back 0,
                // so stage through a fresh temp in that case.
                int work_reg =
                    (dest_reg == REG_ZERO) ? alloc_temp_reg() : dest_reg;
                gen_expr(vm, node->lhs, work_reg);
                emit_psh3(vm, work_reg);
                gen_expr(vm, node->rhs, work_reg); // temp pool is empty here
                // A CALLF inside the RHS (emit_wide_helper, e.g. a
                // bitwise/comparison wide-_BitInt op) resets the temp-reg
                // bitmap, so re-mark work_reg used before anything else can be
                // allocated over it.
                mark_temp_reg_used(work_reg);
                int r_rhs = alloc_temp_reg();
                emit_mov3(vm, r_rhs, work_reg);
                if (work_reg != dest_reg)
                    free_temp_reg(work_reg);
                int r_lhs = alloc_temp_reg();
                emit_pop3(vm, r_lhs);

                int  words     = wide_op ? (operand_ty->size / 8) : 0;
                int  width     = wide_op ? operand_ty->bit_width : 0;
                bool is_signed = wide_op ? !operand_ty->is_unsigned : false;

                // For arithmetic/bitwise ops: allocate a stack temp for the
                // result.
                long long dst_offset = 0;
                bool is_cmp = (node->kind == ND_EQ || node->kind == ND_NE ||
                               node->kind == ND_LT || node->kind == ND_LE);
                if (!is_cmp && wide_op) {
                    if (node_misc(node)->ret_buffer) {
                        dst_offset =
                            (long long)node_misc(node)->ret_buffer->offset;
                    } else {
                        dst_offset = alloc_wide_bitint_temp(vm, words);
                    }
                }

                // ND_ADD/SUB/MUL/DIV/MOD/SHL/SHR dispatch to dedicated WIDE_*
                // opcodes instead of a CALLF into the runtime helper —
                // AND/OR/XOR/comparisons stay on the CALLF/emit_wide_helper
                // path.
                int wide_opcode = 0;
                switch (node->kind) {
                    case ND_ADD:
                        wide_opcode = WIDE_ADD;
                        break;
                    case ND_SUB:
                        wide_opcode = WIDE_SUB;
                        break;
                    case ND_MUL:
                        wide_opcode = WIDE_MUL;
                        break;
                    case ND_DIV:
                        wide_opcode = WIDE_DIV;
                        break;
                    case ND_MOD:
                        wide_opcode = WIDE_MOD;
                        break;
                    case ND_SHL:
                        wide_opcode = WIDE_SHL;
                        break;
                    case ND_SHR:
                        wide_opcode = is_signed ? WIDE_SHR : WIDE_USHR;
                        break;
                    default:
                        break;
                }

                const char *fn = NULL;
                switch (node->kind) {
                    case ND_BITAND:
                        fn = "__cccc_bitint_and";
                        break;
                    case ND_BITOR:
                        fn = "__cccc_bitint_or";
                        break;
                    case ND_BITXOR:
                        fn = "__cccc_bitint_xor";
                        break;
                    case ND_EQ:
                    case ND_NE:
                    case ND_LT:
                    case ND_LE:
                        fn = "__cccc_bitint_cmp";
                        break;
                    case ND_ADD:
                    case ND_SUB:
                    case ND_MUL:
                    case ND_DIV:
                    case ND_MOD:
                    case ND_SHL:
                    case ND_SHR:
                        break; // handled via wide_opcode above
                    default:
                        error_tok(vm, node->tok, "unsupported wide _BitInt op");
                }

                if (node->kind == ND_SHL || node->kind == ND_SHR) {
                    // Shift: dst(A0), src_addr(A1), shift_amount(A2),
                    // words(A3), width(A4)
                    emit_lea3(vm, REG_A0, dst_offset);
                    emit_mov3(vm, REG_A1, r_lhs);
                    emit_mov3(vm, REG_A2, r_rhs); // shift amount is scalar (A2)
                    emit_li3(vm, REG_A3, words);
                    emit_li3(vm, REG_A4, width);
                    if (vm->flags & CCCC_POINTER_CHECKS) {
                        emit_rr(vm, CHKP3, REG_A0, 0);
                        emit_rr(vm, CHKP3, REG_A1, 0);
                    }
                    emit_wide_op(vm, wide_opcode);
                    emit_lea3(vm, dest_reg, dst_offset);
                } else if (is_cmp) {
                    // cmp(a, b, words, width, is_signed) → {-1, 0, 1} in REG_A0
                    emit_mov3(vm, REG_A0, r_lhs);
                    emit_mov3(vm, REG_A1, r_rhs);
                    emit_li3(vm, REG_A2, words);
                    emit_li3(vm, REG_A3, width);
                    emit_li3(vm, REG_A4, is_signed ? 1 : 0);
                    emit_wide_helper(vm, fn, 5);
                    // Convert cmp result to bool per operator
                    int tmp = alloc_temp_reg();
                    emit_li3(vm, tmp, 0);
                    switch (node->kind) {
                        case ND_EQ:
                            emit_rrr(vm, SEQ3, dest_reg, REG_A0, tmp);
                            break;
                        case ND_NE:
                            emit_rrr(vm, SNE3, dest_reg, REG_A0, tmp);
                            break;
                        case ND_LT:
                            emit_rrr(vm, SLT3, dest_reg, REG_A0, tmp);
                            break;
                        case ND_LE:
                            emit_rrr(vm, SLE3, dest_reg, REG_A0, tmp);
                            break;
                        default:
                            break;
                    }
                    free_temp_reg(tmp);
                } else if (node->kind == ND_BITAND || node->kind == ND_BITOR ||
                           node->kind == ND_BITXOR) {
                    // Bitwise: dst(A0), a(A1), b(A2), words(A3), width(A4)
                    emit_lea3(vm, REG_A0, dst_offset);
                    emit_mov3(vm, REG_A1, r_lhs);
                    emit_mov3(vm, REG_A2, r_rhs);
                    emit_li3(vm, REG_A3, words);
                    emit_li3(vm, REG_A4, width);
                    emit_wide_helper(vm, fn, 5);
                    emit_lea3(vm, dest_reg, dst_offset);
                } else {
                    // Arithmetic: dst(A0), a(A1), b(A2), words(A3), width(A4)
                    // (DIV/MOD additionally need is_signed in A5)
                    emit_lea3(vm, REG_A0, dst_offset);
                    emit_mov3(vm, REG_A1, r_lhs);
                    emit_mov3(vm, REG_A2, r_rhs);
                    emit_li3(vm, REG_A3, words);
                    emit_li3(vm, REG_A4, width);
                    if (node->kind == ND_DIV || node->kind == ND_MOD)
                        emit_li3(vm, REG_A5, is_signed ? 1 : 0);
                    if (vm->flags & CCCC_POINTER_CHECKS) {
                        emit_rr(vm, CHKP3, REG_A0, 0);
                        emit_rr(vm, CHKP3, REG_A1, 0);
                        emit_rr(vm, CHKP3, REG_A2, 0);
                    }
                    emit_wide_op(vm, wide_opcode);
                    emit_lea3(vm, dest_reg, dst_offset);
                }
                free_temp_reg(r_rhs);
                free_temp_reg(r_lhs);
            } else {
                // Narrow integer operations (scalar _BitInt or plain int)
                // A promoted LHS is read from its register by the final
                // instruction, unless the RHS may store to it first.
                int r_lhs_prom = -1;
                if (!may_store_to_variable(node->rhs))
                    r_lhs_prom = promoted_operand_reg(vm, node->lhs);
                if (r_lhs_prom < 0)
                    gen_expr(vm, node->lhs,
                             dest_reg); // LHS goes directly to dest

                // LHS might contain a function call which resets temp regs.
                // Re-mark dest_reg as used so r_rhs allocation doesn't clobber
                // it.
                mark_temp_reg_used(dest_reg);

                // Operands fed to the final op, and the temp to release
                // afterwards. Fast path: LHS stays in dest_reg, RHS goes to a
                // fresh temp. Spill path: under register pressure, save
                // LHS to the stack and reuse dest_reg for the RHS so no temp
                // stays live across the RHS recursion — bounds peak register
                // use on deeply nested trees. The spill path also subsumes the
                // rhs_has_call case (PSH3 protects the LHS across any call
                // inside the RHS).
                int r_lhs_op, r_rhs_op, r_free;
                if (r_lhs_prom < 0 &&
                    temp_regs_free() <= TEMP_REG_SPILL_THRESHOLD) {
                    emit_psh3(vm, dest_reg); // save LHS
                    gen_expr(vm, node->rhs,
                             dest_reg);      // RHS reuses dest; pool free
                    r_free = alloc_temp_reg();
                    emit_pop3(vm, r_free);   // reload LHS
                    r_lhs_op = r_free;
                    r_rhs_op = dest_reg;
                } else {
                    int r_rhs = -1;
                    if (!rhs_has_call)
                        r_rhs = promoted_operand_reg(vm, node->rhs);
                    if (r_rhs < 0 && r_lhs_prom >= 0 && dest_reg != REG_ZERO &&
                        dest_reg != r_lhs_prom) {
                        // dest_reg is free: the LHS stays in its own register.
                        gen_expr(vm, node->rhs, dest_reg);
                        mark_temp_reg_used(dest_reg);
                        r_rhs = dest_reg;
                    } else if (r_rhs < 0) {
                        r_rhs = alloc_temp_reg();
                        if (rhs_has_call && r_lhs_prom < 0) {
                            // Save LHS to stack before function call in RHS
                            emit_psh3(vm, dest_reg);
                            gen_expr(vm, node->rhs, r_rhs);
                            // Restore saved LHS from stack
                            emit_pop3(vm, dest_reg);
                        } else {
                            gen_expr(vm, node->rhs, r_rhs);
                        }
                    }
                    r_lhs_op = r_lhs_prom >= 0 ? r_lhs_prom : dest_reg;
                    r_rhs_op = r_rhs;
                    r_free   = r_rhs == dest_reg ? REG_ZERO : r_rhs;
                }

                int  op;
                bool checked_arith = (vm->flags & CCCC_OVERFLOW_CHECKS) &&
                                     !node->ty->is_unsigned &&
                                     !(node->lhs->ty && node->lhs->ty->base);
                switch (node->kind) {
                    case ND_ADD:
                        op = checked_arith ? ADDC : ADD3;
                        break;
                    case ND_SUB:
                        op = checked_arith ? SUBC : SUB3;
                        break;
                    case ND_MUL:
                        op = checked_arith ? MULC : MUL3;
                        break;
                    case ND_DIV:
                        op = node->ty->is_unsigned
                                 ? UDIV3
                                 : (checked_arith ? DIVC : DIV3);
                        break;
                    case ND_MOD:
                        op = node->ty->is_unsigned ? UMOD3 : MOD3;
                        break;
                    case ND_BITAND:
                        op = AND3;
                        break;
                    case ND_BITOR:
                        op = OR3;
                        break;
                    case ND_BITXOR:
                        op = XOR3;
                        break;
                    case ND_SHL:
                        op = SHL3;
                        break;
                    case ND_SHR:
                        op = node->ty->is_unsigned ? USHR3 : SHR3;
                        break;
                    case ND_EQ:
                        op = SEQ3;
                        break;
                    case ND_NE:
                        op = SNE3;
                        break;
                    case ND_LT:
                        op = SLT3;
                        break;
                    case ND_LE:
                        op = SLE3;
                        break;
                    default:
                        error("unsupported int op");
                }
                // Pointer add/sub: bounds check (CHKB/CHKBN) before the add,
                // provenance check (CHKPA) after.
                bool is_ptr_arith =
                    (node->kind == ND_ADD || node->kind == ND_SUB) &&
                    node->lhs->ty && node->lhs->ty->base;
                // A pointer difference (`&a - &b`, an integer result) is also
                // an ND_SUB with a pointer lhs, but its rhs is the
                // subtrahend's address, not a scaled byte offset, so CHKB
                // does not apply. `p - n` is told apart by the result being a
                // pointer.
                bool is_ptr_diff = node->kind == ND_SUB && node->lhs->ty &&
                                   node->lhs->ty->base && node->ty &&
                                   !node->ty->base;
                if (is_ptr_arith && !is_ptr_diff &&
                    (vm->flags & CCCC_BOUNDS_CHECKS))
                    emit_rr(vm, node->kind == ND_SUB ? CHKBN : CHKB, r_lhs_op,
                            r_rhs_op);
                // A fixed-size array has a compile-time bound, which CHKB
                // cannot resolve for stack/global storage.
                long long array_bound = (is_ptr_arith && node->kind == ND_ADD &&
                                         (vm->flags & CCCC_BOUNDS_CHECKS))
                                            ? static_array_bound(node->lhs)
                                            : -1;
                if (array_bound >= node->deref_bytes && array_bound > 0)
                    emit_rri(vm, CHKBS, r_rhs_op, 0,
                             array_bound - node->deref_bytes);
                // --safety=arith: the result must stay inside the object the
                // pointer was recorded for (CHKPA also passes the record on).
                if (is_ptr_arith && !is_ptr_diff &&
                    (vm->flags & CCCC_INVALID_ARITH) &&
                    (vm->flags & CCCC_PROVENANCE_TRACK)) {
                    emit(vm, CHKPA);
                    emit_word(vm, ENCODE_RR(r_lhs_op, r_rhs_op) |
                                      (node->kind == ND_SUB ? CHKPA_SUB : 0));
                }

                // Unsigned 64-bit comparison: use dedicated ULT3/ULE3 opcodes.
                // Shorter types (≤32-bit) are kept zero/sign-extended in 64-bit
                // registers (see emit_int32_wrap) so SLT3/SLE3 already give the
                // correct result.
                bool is_u64_cmp =
                    (node->kind == ND_LT || node->kind == ND_LE) &&
                    node->lhs->ty && node->lhs->ty->is_unsigned &&
                    node->lhs->ty->size == 8;
                if (is_u64_cmp) {
                    op = (node->kind == ND_LT) ? ULT3 : ULE3;
                }

                if (op == ADDC || op == SUBC || op == MULC || op == DIVC)
                    emit_rrrs(vm, op, dest_reg, r_lhs_op, r_rhs_op,
                              checked_width(node->ty));
                else
                    emit_rrr(vm, op, dest_reg, r_lhs_op, r_rhs_op);

                if (node->ty->kind == TY_BITINT)
                    emit_bitint_trunc(vm, node->ty, dest_reg);
                else if (node->kind == ND_ADD || node->kind == ND_SUB ||
                         node->kind == ND_MUL || node->kind == ND_SHL ||
                         // INT_MIN / -1 is 2^31 in the 64-bit register.
                         (node->kind == ND_DIV && !node->ty->is_unsigned))
                    emit_int32_wrap(vm, node->ty, dest_reg);

                free_temp_reg(r_free);
            }

            return;
        }

        case ND_ASSIGN: {
            Obj *promoted_dst = NULL;
            if (node->lhs->kind == ND_VAR &&
                (is_promoted_local(vm, node->lhs->var) ||
                 is_fp_promoted_local(vm, node->lhs->var)))
                promoted_dst = node->lhs->var;
            if (promoted_dst) {
                int  r_val = dest_reg == REG_ZERO ? alloc_temp_reg() : dest_reg;
                bool need_free = dest_reg == REG_ZERO;
                gen_expr(vm, node->rhs, r_val);
                mark_temp_reg_used(r_val);
                emit_promoted_write(vm, promoted_dst, r_val);
                if (need_free)
                    free_temp_reg(r_val);
                return;
            }

            // IMPORTANT: Evaluate RHS *before* computing LHS address!
            // If RHS is a function call, it will clobber temp registers.
            // Computing LHS address after ensures we get a fresh temp reg.

            // a wide _BitInt *bitfield* (node->ty is_wide_bitint via
            // node->lhs->ty == mem->ty) would otherwise fall into the plain
            // MCPY path just below, which copies node->ty->size bytes -- the
            // full declared-type width -- at node->lhs's address. That's
            // wrong twice over for a bitfield: it ignores mem->bit_offset
            // entirely (clobbering any neighbouring bitfield packed into the
            // same bytes) and it ignores mem->bit_width, writing past the
            // struct whenever the storage unit isn't fully present (cccc
            // lays bitfields out compactly -- see src/stdlib/wide_bitint.c's
            // __cccc_bitfield_insert comment). Route through the same
            // byte-granular RMW helper the read side uses, before the
            // generic MCPY arm ever sees this node.
            if (node->lhs->kind == ND_MEMBER &&
                node->lhs->member->is_bitfield &&
                is_wide_bitint(node->lhs->member->ty)) {
                Member *mem   = node->lhs->member;
                bool    own   = !is_temp_reg(dest_reg);
                int     r_src = own ? alloc_temp_reg() : dest_reg;
                gen_expr(vm, node->rhs, r_src); // RHS is address (wide _BitInt)
                mark_temp_reg_used(r_src);

                // gen_addr(node->lhs) below may itself contain a
                // function call (e.g. a pointer sub-expression with side
                // effects), and emit_wide_helper's own CALLF always clobbers
                // every caller-saved temp register regardless -- spill r_src
                // across both, then reload it for the call's A1 arg and (if
                // needed) the assignment's own result value.
                long long r_src_spill = alloc_wide_bitint_temp(vm, 1);
                emit_local_store(vm, ty_long, r_src, r_src_spill);
                if (own)
                    free_temp_reg(r_src);

                int r_dest = own ? alloc_temp_reg() : dest_reg;
                gen_addr(vm, node->lhs,
                         r_dest); // struct base + mem->offset (byte, not bit)
                mark_temp_reg_used(r_dest);

                int r_val = alloc_temp_reg();
                emit_local_load(vm, ty_long, r_val, r_src_spill);

                if (vm->flags & CCCC_POINTER_CHECKS) {
                    mark_temp_reg_used(r_val);
                    emit_rr(vm, CHKP3, r_dest, 0);
                    emit_rr(vm, CHKP3, r_val, 0);
                }

                emit_mov3(vm, REG_A0, r_dest);
                emit_mov3(vm, REG_A1, r_val);
                emit_li3(vm, REG_A2, mem->bit_offset);
                emit_li3(vm, REG_A3, mem->bit_width);
                emit_wide_helper(vm, "__cccc_bitfield_insert", 4);

                free_temp_reg(r_val);
                if (own)
                    free_temp_reg(r_dest);

                // The result is the right side cut to the field's width.
                if (dest_reg != REG_ZERO) {
                    int       words = mem->ty->size / 8;
                    long long value = alloc_wide_bitint_temp(vm, words);
                    emit_lea3(vm, REG_A0, value);
                    emit_local_load(vm, ty_long, REG_A1, r_src_spill);
                    emit_li3(vm, REG_A2, 0);
                    emit_li3(vm, REG_A3, mem->bit_width);
                    emit_li3(vm, REG_A4, words);
                    emit_li3(vm, REG_A5, mem->ty->is_unsigned ? 0 : 1);
                    emit_wide_helper(vm, "__cccc_bitfield_extract", 6);
                    emit_lea3(vm, dest_reg, value);
                }
                return;
            }

            // For struct/union assignments, we need memcpy (both LHS and RHS
            // are addresses)
            if (node->ty &&
                (node->ty->kind == TY_STRUCT || node->ty->kind == TY_UNION ||
                 node->ty->is_vector || is_wide_bitint(node->ty))) {
                // Struct/union/wide-_BitInt assignment: memcpy from RHS to
                // LHS
                bool own_src = !is_temp_reg(dest_reg);
                int  r_src   = own_src ? alloc_temp_reg() : dest_reg;
                gen_expr(vm, node->rhs, r_src); // RHS is address
                mark_temp_reg_used(r_src);

                // As for scalars below, the source waits in a stack slot while
                // a call or a deep expression computes the destination.
                bool spill = contains_funcall(node->lhs) ||
                             temp_regs_free() <= TEMP_REG_SPILL_THRESHOLD;
                long long r_src_spill = 0;
                if (spill) {
                    r_src_spill = alloc_wide_bitint_temp(vm, 1);
                    emit_local_store(vm, ty_long, r_src, r_src_spill);
                }

                int r_dest = alloc_temp_reg(); // not r_src, still in use
                if (spill)
                    free_temp_reg(r_src);
                gen_addr(vm, node->lhs, r_dest); // LHS address

                if (spill) {
                    mark_temp_reg_used(r_dest);
                    mark_temp_reg_used(r_src);
                    emit_local_load(vm, ty_long, r_src, r_src_spill);
                }

                // Struct/union/wide-_BitInt assignment reaches memory only
                // through this MCPY, so it carries its own checks. A
                // compile-time-known local-frame address needs none.
                if (vm->flags & (CCCC_POINTER_CHECKS | CCCC_BOUNDS_CHECKS)) {
                    mark_temp_reg_used(r_dest);
                    mark_temp_reg_used(r_src);
                    if (!addr_is_local_frame(vm, node->lhs)) {
                        if (vm->flags & CCCC_POINTER_CHECKS)
                            emit_rr(vm, CHKP3, r_dest, 0);
                        if (vm->flags & CCCC_BOUNDS_CHECKS)
                            emit_rri(vm, CHKD, r_dest, 0,
                                     (long long)node->ty->size);
                    }
                    if (!addr_is_local_frame(vm, node->rhs)) {
                        if (vm->flags & CCCC_POINTER_CHECKS)
                            emit_rr(vm, CHKP3, r_src, 0);
                        if (vm->flags & CCCC_BOUNDS_CHECKS)
                            emit_rri(vm, CHKD, r_src, 0,
                                     (long long)node->ty->size);
                    }
                }

                if (is_tagged_atomic(vm, node->lhs->ty))
                    emit_race_atomic(vm, node->ty, r_dest, RACE_STORE, 0);
                // MCPY: REG_A0=dest, REG_A1=src, REG_A2=size
                emit_mov3(vm, REG_A0, r_dest);
                emit_mov3(vm, REG_A1, r_src);
                emit_li3(vm, REG_A2, node->ty->size);
                emit(vm, MCPY);
                emit_mem_shadow(vm, CHKT3_MODE_MCPY);

                if (own_src)
                    free_temp_reg(r_src);
                free_temp_reg(r_dest);

                // Assignment expression result is the destination address
                if (dest_reg != REG_ZERO) {
                    emit_mov3(vm, dest_reg, REG_A0);
                }
                return;
            }

            // First, evaluate RHS into a temporary or dest_reg
            bool need_free = dest_reg == REG_ZERO;
            int  r_val     = need_free ? alloc_temp_reg() : dest_reg;
            gen_expr(vm, node->rhs, r_val);

            // CRITICAL: If RHS contained a function call, reset_temp_regs() was
            // called. We need to re-mark r_val as in-use before allocating
            // r_addr!
            mark_temp_reg_used(r_val);

            // Fused local store: skip LEA3+STR for simple locals
            bool lhs_fused = node->lhs->kind == ND_VAR &&
                             is_simple_local_scalar(vm, node->lhs);
            // A call in the LHS address (`form[strlen(form) - 1] = 's'`)
            // clobbers r_val, so it waits in a stack slot. Under register
            // pressure it does too, which frees its register for the address.
            bool spill = !lhs_fused &&
                         (contains_funcall(node->lhs) ||
                          temp_regs_free() <= TEMP_REG_SPILL_THRESHOLD);
            long long r_val_spill = 0;
            if (spill) {
                r_val_spill = alloc_wide_bitint_temp(vm, 1);
                emit_local_store(vm, node->ty, r_val, r_val_spill);
            }

            int         r_addr = -1;
            IndexedRegs ix;
            bool lhs_indexed = !lhs_fused && node->lhs->kind == ND_DEREF &&
                               gen_indexed_regs(vm, node->lhs, &ix);
            if (!lhs_fused && !lhs_indexed) {
                // Now compute LHS address (after any function calls in RHS are
                // done)
                r_addr = alloc_temp_reg(); // not r_val, which is still in use
                if (spill)
                    free_temp_reg(r_val);
                gen_addr(vm, node->lhs, r_addr);
            }

            if (spill) {
                if (r_addr >= 0)
                    mark_temp_reg_used(r_addr);
                mark_temp_reg_used(r_val);
                emit_local_load(vm, node->ty, r_val, r_val_spill);
            }

            bool lhs_saved_union_flag = vm->compiler.in_union_member_access;
            vm->compiler.in_union_member_access =
                is_union_member_access(node->lhs);

            // Handle Bitfields specially (Read-Modify-Write)
            if (node->lhs->kind == ND_MEMBER &&
                node->lhs->member->is_bitfield) {
                emit_bitfield_store(vm, node->lhs, r_val, r_addr,
                                    !addr_is_local_frame(vm, node->lhs));
            } else if (lhs_fused) {
                emit_local_store(vm, node->ty, r_val, node->lhs->var->offset);
            } else if (lhs_indexed) {
                emit_store_indexed(vm, node->ty, r_val, &ix);
            } else {
                // Standard store. The assignment's own type has no qualifiers.
                emit_lvalue_store(vm, node->lhs, node->lhs->ty, r_val, r_addr,
                                  !addr_is_local_frame(vm, node->lhs));
            }

            vm->compiler.in_union_member_access = lhs_saved_union_flag;

            // --safety=uninit: a written scalar local is initialised. A VLA
            // declaration assigns through ND_VLA_PTR.
            if (vm->flags & CCCC_UNINIT_DETECTION) {
                if (node->lhs->kind == ND_VLA_PTR)
                    emit_marki(vm, node->lhs->var->offset);
                else if (node->lhs->kind == ND_VAR && node->lhs->var->is_local &&
                         !node->lhs->var->is_param && node->lhs->var->ty &&
                         node->lhs->var->ty->kind != TY_ARRAY &&
                         node->lhs->var->ty->kind != TY_STRUCT &&
                         node->lhs->var->ty->kind != TY_UNION)
                    emit_marki(vm, node->lhs->var->offset);
            }

            if (r_addr >= 0)
                free_temp_reg(r_addr);
            if (lhs_indexed)
                free_indexed_regs(&ix);

            if (dest_reg != REG_ZERO && dest_reg != r_val) {
                emit_mov3(vm, dest_reg, r_val);
            }
            if (dest_reg != REG_ZERO && node->lhs->kind == ND_MEMBER &&
                node->lhs->member->is_bitfield &&
                node->lhs->member->bit_width < 64)
                emit_bitfield_value(vm, node->lhs->member, dest_reg, 0);

            if (need_free) {
                free_temp_reg(r_val);
            }
            return;
        }

        case ND_COND: {
            // Ternary: cond ? then : else.
            // Reuse dest_reg for the condition scratch to avoid O(depth)
            // register accumulation on deeply nested && / || conditions
            // gap). Guard: dest_reg may be REG_ZERO (discarded expression
            // statement) — the zero register silently discards writes, so the
            // condition is always read back as 0, making the branch always take
            // the else arm. Allocate a real temp when dest_reg == REG_ZERO and
            // free it before generating the branches.
            int r_cond = (dest_reg == REG_ZERO) ? alloc_temp_reg() : dest_reg;
            mark_temp_reg_used(r_cond);
            PatchList to_else = {0};
            gen_branch(vm, node_ctl(node)->cond, false, r_cond, &to_else);
            if (r_cond != dest_reg)
                free_temp_reg(r_cond);

            gen_expr(vm, node_ctl(node)->then, dest_reg);
            emit(vm, JMP);
            Pc jmp_end = emit_word_ptr(vm);

            patch_list_resolve(vm, &to_else, vm->text_ptr + 1);
            gen_expr(vm, node_ctl(node)->els, dest_reg);
            vm->text_seg[jmp_end] = vm->text_ptr + 1;
            return;
        }

        case ND_COMMA:
            gen_discarded(vm, node->lhs, dest_reg);
            gen_expr(vm, node->rhs, dest_reg);
            return;

        case ND_MEMBER: {
            // For float/double members, dest_reg is a float register, and
            // FREG_A0-A7 have the same raw numbers as REG_A0-A7 (same hazard
            // ND_VAR's flonum branch above avoids). Use a temp register for the
            // address so it never aliases the value register the load targets.
            // Bitfields are always integer-typed, so temp_addr is only set on
            // the standard-member path below.
            bool local_frame = addr_is_local_frame(vm, node);
            bool temp_addr = !node->member->is_bitfield && is_flonum(node->ty);
            int  r_addr    = temp_addr ? alloc_temp_reg() : dest_reg;
            gen_addr(vm, node, r_addr);

            bool saved_union_flag = vm->compiler.in_union_member_access;
            vm->compiler.in_union_member_access = is_union_member_access(node);

            if (node->member->is_bitfield) {
                Member *mem = node->member;
                if (is_wide_bitint(mem->ty)) {
                    // mem->ty is wide, so emit_load's wide-_BitInt
                    // arm would just hand back r_addr unchanged (wide values
                    // are address-based, not register-based) -- the scalar
                    // SHR3/AND3/SHL3 shift/mask code below would then run on
                    // that *address*, corrupting it. r_addr is still the raw
                    // container base (struct + mem->offset, not adjusted for
                    // mem->bit_offset -- gen_addr doesn't know this member is
                    // a bitfield), and the enclosing struct isn't guaranteed
                    // to hold the full mem->ty->size bytes at all (compact
                    // bitfield layout), so a whole-container load is out
                    // regardless. Extract byte-granularly instead, into a
                    // fresh words-sized (mem->ty's own declared width) temp,
                    // sign/zero-extended per mem->ty->is_unsigned; see
                    // src/stdlib/wide_bitint.c's __cccc_bitfield_extract.
                    int       words      = mem->ty->size / 8;
                    long long dst_offset = alloc_wide_bitint_temp(vm, words);
                    // r_addr aliases dest_reg here (temp_addr is false for
                    // bitfields), which may itself be REG_A0 -- move it into
                    // A1 before the A0 lea can overwrite it.
                    emit_mov3(vm, REG_A1, r_addr);
                    emit_lea3(vm, REG_A0, dst_offset);
                    emit_li3(vm, REG_A2, mem->bit_offset);
                    emit_li3(vm, REG_A3, mem->bit_width);
                    emit_li3(vm, REG_A4, words);
                    emit_li3(vm, REG_A5, mem->ty->is_unsigned ? 0 : 1);
                    if (vm->flags & CCCC_POINTER_CHECKS)
                        emit_rr(vm, CHKP3, REG_A1, 0);
                    emit_wide_helper(vm, "__cccc_bitfield_extract", 6);
                    emit_lea3(vm, dest_reg, dst_offset);
                } else {
                    emit_bitfield_load(vm, node, dest_reg, r_addr, !local_frame);
                }
            } else {
                // Standard member
                if (node->ty->kind != TY_ARRAY && node->ty->kind != TY_STRUCT &&
                    node->ty->kind != TY_UNION) {
                    emit_lvalue_load(vm, node, node->ty, dest_reg, r_addr,
                                     !local_frame);
                }
            }
            vm->compiler.in_union_member_access = saved_union_flag;
            if (temp_addr)
                free_temp_reg(r_addr);
            return;
        }

        case ND_CAST:
            // A discarded `A++` needs only the store, not the `+ -1` that
            // rebuilds its old value (see new_inc_dec).
            if (dest_reg == REG_ZERO && node->is_inc_dec_result &&
                node->lhs->kind == ND_COMMA) {
                gen_expr(vm, node->lhs->lhs, REG_ZERO);
                return;
            }
            if (dest_reg == REG_ZERO && node->is_inc_dec_result &&
                node->lhs->kind == ND_ADD && node->lhs->lhs &&
                cg_opt_enabled(vm)) {
                Node *rmw = node->lhs->lhs;
                while (rmw->kind == ND_CAST && rmw->lhs)
                    rmw = rmw->lhs;
                gen_expr(vm, rmw, REG_ZERO);
                return;
            }
            if (is_float16(node->lhs->ty) && is_float16(node->ty)) {
                gen_expr(vm, node->lhs, dest_reg);
                return;
            }
            if (is_float16(node->lhs->ty) && dest_reg == REG_ZERO) {
                gen_expr(vm, node->lhs, REG_ZERO);
                return;
            }
            // A half is rounded from a float register but lives in an integer
            // one.
            if (is_float16(node->ty) && dest_reg >= REG_A0 &&
                dest_reg <= REG_A7) {
                int r = gen_float_for(vm, node, dest_reg);
                emit_mov3(vm, dest_reg, r);
                free_temp_reg(r);
                return;
            }
            // (_Bool)h is C truthiness of the value, so -0.0 is false.
            if (is_float16(node->lhs->ty) && node->ty->kind == TY_BOOL) {
                int r = alloc_temp_reg();
                gen_expr(vm, node->lhs, r);
                mark_temp_reg_used(r);
                emit_rr(vm, H2FR, r, r);
                emit_rr(vm, FNZ3, dest_reg, r);
                free_temp_reg(r);
                return;
            }
            // C truthiness, not truncation: (_Bool)0.5 is 1.
            if (node->ty->kind == TY_BOOL &&
                (is_flonum(node->lhs->ty) || is_complex(node->lhs->ty))) {
                if (dest_reg == REG_ZERO)
                    gen_expr(vm, node->lhs, REG_ZERO);
                else
                    gen_cond_expr(vm, node->lhs, dest_reg);
                return;
            }
            if (is_complex(node->lhs->ty) && !is_flonum(node->ty) &&
                !is_float16(node->ty)) {
                int r_real, r_imag;
                gen_complex_to_scratch(vm, node->lhs, &r_real, &r_imag);
                emit_rr(vm,
                        fop_for_type(node->lhs->ty->base,
                                     is_u64_int(node->ty) ? F2U3 : F2I3),
                        dest_reg, r_real);
                free_temp_reg(r_real);
                free_temp_reg(r_imag);
                return;
            }
            if (is_complex(node->lhs->ty)) {
                int imag_reg = (dest_reg == FREG_A7) ? FREG_A6 : FREG_A7;
                gen_complex_expr(vm, node->lhs, dest_reg, imag_reg);
                if (is_float16(node->ty))
                    emit_rr(vm, FR2H, dest_reg, dest_reg);
                else if (node->ty->kind == TY_FLOAT)
                    emit_fround_f32(vm, dest_reg, dest_reg);
                return;
            }
            // Wide _BitInt conversion handling
            if (is_wide_bitint(node->lhs->ty) || is_wide_bitint(node->ty)) {
                Type *src = node->lhs->ty;
                Type *dst = node->ty;
                if (is_wide_bitint(dst) && !is_wide_bitint(src)) {
                    // Narrow int/float → wide _BitInt
                    long long dst_offset =
                        alloc_wide_bitint_temp(vm, dst->size / 8);
                    if (is_flonum(src)) {
                        // float/double → wide: pass double bits as raw int64
                        // Float regs always store as double internally, so FR2R
                        // gives us the IEEE-754 double representation
                        // regardless of f32/f64.
                        int r_tmp = alloc_temp_reg();
                        gen_expr(vm, node->lhs,
                                 r_tmp); // puts float/double in float reg
                        emit_rr(vm, FR2R, REG_A1,
                                r_tmp);  // double bits → int reg
                        free_temp_reg(r_tmp);
                        emit_lea3(vm, REG_A0, dst_offset);
                        emit_li3(vm, REG_A2, dst->size / 8); // words
                        emit_li3(vm, REG_A3, dst->bit_width);
                        emit_li3(vm, REG_A4, !dst->is_unsigned);
                        emit_wide_helper(vm, "__cccc_bitint_from_double", 5);
                    } else {
                        // Nested in REG_A1, each level would take a register.
                        int r_val = is_temp_reg(dest_reg) ? dest_reg : REG_A1;
                        gen_expr(vm, node->lhs, r_val); // narrow int value
                        if (r_val != REG_A1)
                            emit_mov3(vm, REG_A1, r_val);
                        emit_lea3(vm, REG_A0, dst_offset); // a call resets it
                        emit_li3(vm, REG_A2, dst->size / 8); // words
                        emit_li3(vm, REG_A3, dst->bit_width);
                        bool        zero_extend = src->is_unsigned ||
                                                  src->kind == TY_BOOL ||
                                                  src->kind == TY_PTR;
                        const char *fn = zero_extend ? "__cccc_bitint_from_u64"
                                                     : "__cccc_bitint_from_i64";
                        emit_wide_helper(vm, fn, 4);
                    }
                    emit_lea3(vm, dest_reg, dst_offset);
                    return;
                } else if (!is_wide_bitint(dst) && is_wide_bitint(src)) {
                    // Wide _BitInt → narrow int/float
                    bool own   = !is_temp_reg(dest_reg);
                    int  r_src = own ? alloc_temp_reg() : dest_reg;
                    gen_expr(vm, node->lhs, r_src); // address of wide value
                    emit_mov3(vm, REG_A0, r_src);
                    if (own)
                        free_temp_reg(r_src);
                    emit_li3(vm, REG_A1, src->size / 8); // words
                    emit_li3(vm, REG_A2, src->bit_width);
                    emit_li3(vm, REG_A3, !src->is_unsigned);
                    if (is_flonum(dst)) {
                        emit_wide_helper(vm, "__cccc_bitint_to_double", 4);
                        // result is raw double bits in REG_A0; reinterpret as
                        // float reg
                        emit_rr(vm, R2FR, dest_reg, REG_A0);
                        if (dst->kind == TY_FLOAT)
                            emit_fround_f32(vm, dest_reg, dest_reg);
                    } else if (dst->kind == TY_BOOL) {
                        // (_Bool) must reflect the whole value, not just the
                        // low word: a wide value with only high bits set is
                        // still true.
                        emit_li3(vm, REG_A1,
                                 src->size / 8); // words (A0 = address)
                        emit_wide_helper(vm, "__cccc_bitint_nonzero", 2);
                        emit_mov3(vm, dest_reg, REG_A0);
                    } else {
                        emit_wide_helper(vm, "__cccc_bitint_to_i64", 4);
                        emit_mov3(vm, dest_reg, REG_A0);
                        // Apply target int truncation
                        if (dst->kind == TY_BOOL)
                            emit_rrr(vm, SNE3, dest_reg, dest_reg, REG_ZERO);
                        else if (dst->kind == TY_CHAR)
                            emit_rr(vm, dst->is_unsigned ? ZX1 : SX1, dest_reg,
                                    dest_reg);
                        else if (dst->kind == TY_SHORT)
                            emit_rr(vm, dst->is_unsigned ? ZX2 : SX2, dest_reg,
                                    dest_reg);
                        else if (dst->kind == TY_INT ||
                                 (dst->kind == TY_ENUM && dst->size == 4))
                            emit_rr(vm, dst->is_unsigned ? ZX4 : SX4, dest_reg,
                                    dest_reg);
                        else if (dst->kind == TY_BITINT)
                            emit_bitint_trunc(vm, dst, dest_reg);
                    }
                    return;
                } else if (is_wide_bitint(src) && is_wide_bitint(dst)) {
                    // Wide → wide: sign/zero-extend (per src signedness) when
                    // growing, or truncate when shrinking.
                    int       words_src = src->size / 8;
                    int       words_dst = dst->size / 8;
                    long long dst_offset =
                        alloc_wide_bitint_temp(vm, words_dst);
                    bool own   = !is_temp_reg(dest_reg);
                    int  r_src = own ? alloc_temp_reg() : dest_reg;
                    gen_expr(vm, node->lhs, r_src);
                    emit_lea3(vm, REG_A0, dst_offset);
                    emit_mov3(vm, REG_A1, r_src);
                    if (own)
                        free_temp_reg(r_src);
                    emit_li3(vm, REG_A2, words_src);
                    emit_li3(vm, REG_A3, src->bit_width);
                    emit_li3(vm, REG_A4, words_dst);
                    emit_li3(vm, REG_A5, dst->bit_width);
                    emit_li3(vm, REG_A6, !src->is_unsigned);
                    emit_wide_helper(vm, "__cccc_bitint_extend", 7);
                    emit_lea3(vm, dest_reg, dst_offset);
                    return;
                }
            }
            bool to_int = !is_flonum(node->ty) && !is_float16(node->ty) &&
                          (is_flonum(node->lhs->ty) || is_float16(node->lhs->ty));
            int  r_src  = dest_reg;
            if (to_int)
                r_src = gen_float_for(vm, node->lhs, dest_reg);
            else
                gen_expr(vm, node->lhs, dest_reg);
            // A half widens to a double for the conversion and rounds back
            // once at the end (H2FR/FR2H).
            Type *src_ty = node->lhs->ty;
            Type *dst_ty = node->ty;
            if (is_float16(src_ty)) {
                emit_rr(vm, H2FR, r_src, r_src);
                src_ty = ty_double;
            }
            if (is_float16(dst_ty))
                dst_ty = ty_double;
            // Add type conversion if needed
            if (is_flonum(dst_ty) && !is_flonum(src_ty)) {
                // int -> float
                emit_rr(vm,
                        fop_for_type(dst_ty,
                                     is_u64_int(node->lhs->ty) ? U2F3 : I2F3),
                        dest_reg, dest_reg);
            } else if (!is_flonum(dst_ty) && is_flonum(src_ty)) {
                // float -> int
                emit_rr(
                    vm,
                    fop_for_type(src_ty, is_u64_int(node->ty) ? F2U3 : F2I3),
                    dest_reg, r_src);
                if (r_src != dest_reg)
                    free_temp_reg(r_src);
            } else if (dst_ty->kind == TY_FLOAT && src_ty->kind != TY_FLOAT) {
                emit_fround_f32(vm, dest_reg, dest_reg);
            } else if (src_ty->kind == TY_FLOAT && is_flonum(dst_ty) &&
                       dst_ty->kind != TY_FLOAT) {
                // Widening quiets a signaling NaN.
                emit_fround_f32(vm, dest_reg, dest_reg);
            } else if (!is_flonum(dst_ty) && !is_flonum(src_ty)) {
                // Integer conversion - handle truncation/extension
                //
                // TY_ENUM was never checked here at all before this
                // fix -- every enum (whether a plain `enum E {...}` or a
                // C23 `enum E : T`) is TY_ENUM, never TY_CHAR/TY_SHORT/
                // TY_INT, so a cast whose *target* is an enum type fell
                // through this whole if/else chain doing nothing, leaving
                // whatever sign/zero-extension the source expression
                // happened to already have in the 64-bit register. That was
                // silently correct only by accident: a subsequent *store*
                // to memory narrows to the variable's own declared width
                // regardless (e.g. `enum ByteColor wrap = (enum
                // ByteColor)256;` still truncates via the 1-byte store, not
                // this cast), so it never showed up as a wrong stored
                // value. It DOES show up in any register-level use that
                // doesn't go through a narrow store first -- e.g. `(enum E)
                // -1 < 0` for an unsigned `enum E`, which can now
                // produce (an enum with no explicit underlying type widens
                // to unsigned when every enumerator is non-negative but one
                // exceeds INT32_MAX): the comparison's SLT3/ULT3 choice
                // (codegen_expr.c's is_u64_cmp) relies on a ≤32-bit
                // unsigned value already being zero-extended in its 64-bit
                // register, which never happened for TY_ENUM. Also latent
                // (found, not newly introduced) for a earlier `enum E :
                // unsigned char`/`unsigned short` in the same
                // register-level shape -- fixed here too since it's the
                // same missing arm, not a separate change.
                if (node->ty->kind == TY_CHAR ||
                    (node->ty->kind == TY_ENUM && node->ty->size == 1)) {
                    emit_rr(vm, node->ty->is_unsigned ? ZX1 : SX1, dest_reg,
                            dest_reg);
                } else if (node->ty->kind == TY_SHORT ||
                           (node->ty->kind == TY_ENUM && node->ty->size == 2)) {
                    emit_rr(vm, node->ty->is_unsigned ? ZX2 : SX2, dest_reg,
                            dest_reg);
                } else if (node->ty->kind == TY_INT ||
                           (node->ty->kind == TY_ENUM && node->ty->size == 4)) {
                    emit_rr(vm, node->ty->is_unsigned ? ZX4 : SX4, dest_reg,
                            dest_reg);
                } else if (node->ty->kind == TY_BOOL) {
                    emit_rrr(vm, SNE3, dest_reg, dest_reg,
                             REG_ZERO); // dest_reg = (dest_reg != 0)
                } else if (node->ty->kind == TY_BITINT) {
                    // Container sign/zero-extend then bit-precise truncate
                    if (node->ty->size == 1)
                        emit_rr(vm, node->ty->is_unsigned ? ZX1 : SX1, dest_reg,
                                dest_reg);
                    else if (node->ty->size == 2)
                        emit_rr(vm, node->ty->is_unsigned ? ZX2 : SX2, dest_reg,
                                dest_reg);
                    else if (node->ty->size == 4)
                        emit_rr(vm, node->ty->is_unsigned ? ZX4 : SX4, dest_reg,
                                dest_reg);
                    emit_bitint_trunc(vm, node->ty, dest_reg);
                }
            }
            if (is_float16(node->ty))
                emit_rr(vm, FR2H, dest_reg, dest_reg);
            return;

        case ND_FUNCALL: {
            // Capture and clear the tail-call flag immediately so that argument
            // sub-calls (e.g. return f(g(x))) and inlined bodies never see it.
            // The captured value is used below when deciding CALL vs CALLT.
            bool is_tail                    = vm->compiler.emitting_tail_call;
            vm->compiler.emitting_tail_call = false;

            pass_first_union_members(vm, node);

            // Check if this is a builtin alloca call (used for VLAs, and for an
            // explicit __builtin_alloca)
            if (node->lhs->kind == ND_VAR &&
                node->lhs->var->is_builtin_alloca) {
                // Special handling for alloca: uses the ALCA/ALCV opcode pair
                // (alloca and VLA backing storage is automatic
                // storage, not a user allocation, so it must never show up in
                // a leak report; both have MALC's exact register shape, just
                // tagged with a different AllocKind). Which
                // opcode depends on which one this call actually is:
                // node->is_vla_alloca_call is set only by parse.c's
                // new_alloca(), reached only through a VLA declaration's
                // lowering -- an explicit __builtin_alloca call never sets it.
                // The two are NOT interchangeable for reclamation: a
                // VLA's storage dies at the end of its declaring *block*
                // (ALCV/ALLOC_KIND_FRAME, swept by HREL below), a bare
                // alloca's storage lives until the *function* returns (ALCA/
                // ALLOC_KIND_ALLOCA, swept only at LEV3) -- see ALCA's/ALCV's
                // own comments in ops.h.
                if (!node->args) {
                    error_tok(vm, node->tok, "alloca requires a size argument");
                }
                // Evaluate size argument into REG_A0 (ALCA/ALCV read from
                // REG_A0)
                reset_temp_regs();
                gen_expr(vm, node->args, REG_A0);
                if (node->args->next) { // __builtin_alloca_with_align
                    gen_expr(vm, node->args->next, REG_A1);
                    emit(vm, ALCAA);
                } else {
                    if (node->is_vla_alloca_call)
                        emit_hmrk(vm, vm->vla_depth++);
                    emit(vm, node->is_vla_alloca_call ? ALCV : ALCA);
                }
                if (dest_reg != REG_A0) {
                    emit_mov3(vm, dest_reg, REG_A0);
                }
                return;
            }

            // Check if this is VM-managed signal() builtin
            if (is_extern_func_name(node->lhs, "signal") ||
                (node->lhs->kind == ND_VAR &&
                 node->lhs->var == vm->compiler.builtin_signal)) {
                if (!node->args || !node->args->next) {
                    error_tok(vm, node->tok,
                              "signal requires sig and handler arguments");
                }
                reset_temp_regs();
                gen_expr(vm, node->args, REG_A0);       // sig
                gen_expr(vm, node->args->next, REG_A1); // handler
                emit(vm, VSIGNAL);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }

            // Check if this is VM-managed raise() builtin
            if (is_extern_func_name(node->lhs, "raise") ||
                (node->lhs->kind == ND_VAR &&
                 node->lhs->var == vm->compiler.builtin_raise)) {
                if (!node->args) {
                    error_tok(vm, node->tok, "raise requires a sig argument");
                }
                reset_temp_regs();
                gen_expr(vm, node->args, REG_A0); // sig
                emit(vm, VRAISE);
                /* VRAISE may jump into a VM handler; when the handler returns
                   it lands here. Normalise REG_A0 = 0 so raise() always returns
                   0. */
                emit_li3(vm, REG_A0, 0);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }

            // Check if this is setjmp builtin (or its _setjmp alias).
            if (node->lhs->kind == ND_VAR &&
                (obj_is_reserved_builtin(node->lhs->var, "setjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "_setjmp"))) {
                if (!node->args) {
                    error_tok(vm, node->tok,
                              "setjmp requires a jmp_buf argument");
                }
                reset_temp_regs();
                int r_env = alloc_temp_reg();
                gen_expr(vm, node->args, r_env);
                mark_temp_reg_used(r_env);
                emit_mov3(vm, REG_A0, r_env);
                emit(vm, SETJMP); // Save context, returns 0 in REG_A0
                if (dest_reg != REG_A0) {
                    emit_mov3(vm, dest_reg, REG_A0);
                }
                return;
            }

            // Check if this is longjmp builtin (or its _longjmp alias).
            if (node->lhs->kind == ND_VAR &&
                (obj_is_reserved_builtin(node->lhs->var, "longjmp") ||
                 obj_is_reserved_builtin(node->lhs->var, "_longjmp"))) {
                if (!node->args || !node->args->next) {
                    error_tok(vm, node->tok,
                              "longjmp requires jmp_buf and int arguments");
                }
                // LONGJMP: env in REG_A0, val in REG_A1. Evaluate val (the
                // operand that may contain a call) first, then the env
                // address last, so the call can't clobber the register the
                // env address lands in -- then move both into place. Passing
                // REG_A0/REG_A1 straight to gen_expr for a call-bearing val
                // segfaults the subsequent LONGJMP restore.
                reset_temp_regs();
                int r_val = alloc_temp_reg();
                gen_expr(vm, node->args->next, r_val); // val
                mark_temp_reg_used(r_val);
                int r_env = alloc_temp_reg();
                gen_expr(vm, node->args, r_env);       // env (jmp_buf address)
                mark_temp_reg_used(r_env);
                emit_mov3(vm, REG_A0, r_env);
                emit_mov3(vm, REG_A1, r_val);
                emit(vm, LONGJMP); // Restore context and jump (does not return)
                return;
            }

            if (is_extern_func_name(node->lhs, "dlopen")) {
                reset_temp_regs();
                if (!node->args || !node->args->next)
                    error_tok(vm, node->tok,
                              "dlopen requires path and mode arguments");
                gen_expr(vm, node->args, REG_A0);
                gen_expr(vm, node->args->next, REG_A1);
                emit(vm, DLOPEN);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }

            if (is_extern_func_name(node->lhs, "dlsym")) {
                reset_temp_regs();
                if (!node->args || !node->args->next)
                    error_tok(vm, node->tok,
                              "dlsym requires handle and symbol arguments");
                gen_expr(vm, node->args, REG_A0);
                gen_expr(vm, node->args->next, REG_A1);
                emit(vm, DLSYM);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }

            if (is_extern_func_name(node->lhs, "dlclose")) {
                reset_temp_regs();
                if (!node->args)
                    error_tok(vm, node->tok,
                              "dlclose requires a handle argument");
                gen_expr(vm, node->args, REG_A0);
                emit(vm, DLCLOSE);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }

            if (is_extern_func_name(node->lhs, "dlerror")) {
                reset_temp_regs();
                emit(vm, DLERROR);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }

            // When CCCC_VM_HEAP is set, route malloc/free/calloc/realloc
            // through VM heap opcodes instead of system allocators via FFI.
            if (vm->flags & CCCC_VM_HEAP) {
                if (is_extern_func_name(node->lhs, "malloc")) {
                    if (!node->args)
                        error_tok(vm, node->tok,
                                  "malloc requires a size argument");
                    reset_temp_regs();
                    gen_expr(vm, node->args, REG_A0);
                    emit(vm, MALC);
                    if (dest_reg != REG_A0)
                        emit_mov3(vm, dest_reg, REG_A0);
                    return;
                }
                if (is_extern_func_name(node->lhs, "free")) {
                    if (!node->args)
                        error_tok(vm, node->tok,
                                  "free requires a pointer argument");
                    reset_temp_regs();
                    gen_expr(vm, node->args, REG_A0);
                    emit(vm, MFRE);
                    return;
                }
                // free_sized/free_aligned_sized (C23) route through the same
                // MFRE opcode as free: MFRE finds the block itself and already falls back to the host free() for
                // non-VM-heap pointers (ops.c op_MFRE_fn), so the
                // size/alignment arguments are only evaluated for side effects
                // and otherwise discarded. Without this, a VM-heap malloc()
                // paired with free_sized() would hand a VM-heap pointer
                // straight to the host's free_sized via FFI and abort
                // fallout: VM heap is on by default now).
                if (is_extern_func_name(node->lhs, "free_sized")) {
                    if (!node->args || !node->args->next)
                        error_tok(vm, node->tok,
                                  "free_sized requires ptr and size arguments");
                    reset_temp_regs();
                    Node *fs_args[] = {node->args, node->args->next};
                    int   fs_regs[] = {REG_A0, REG_A1};
                    gen_args_to_regs(vm, fs_args, 2, fs_regs);
                    emit(vm, MFRE);
                    return;
                }
                if (is_extern_func_name(node->lhs, "free_aligned_sized")) {
                    if (!node->args || !node->args->next ||
                        !node->args->next->next)
                        error_tok(vm, node->tok,
                                  "free_aligned_sized requires ptr, alignment, "
                                  "and size arguments");
                    reset_temp_regs();
                    Node *fa_args[] = {node->args, node->args->next,
                                       node->args->next->next};
                    int   fa_regs[] = {REG_A0, REG_A1, REG_A2};
                    gen_args_to_regs(vm, fa_args, 3, fa_regs);
                    emit(vm, MFRE);
                    return;
                }
                if (is_extern_func_name(node->lhs, "calloc")) {
                    if (!node->args || !node->args->next)
                        error_tok(vm, node->tok,
                                  "calloc requires nmemb and size arguments");
                    reset_temp_regs();
                    Node *ca_args[] = {node->args, node->args->next};
                    int   ca_regs[] = {REG_A0, REG_A1};
                    gen_args_to_regs(vm, ca_args, 2, ca_regs);
                    emit(vm, CALC);
                    if (dest_reg != REG_A0)
                        emit_mov3(vm, dest_reg, REG_A0);
                    return;
                }
                if (is_extern_func_name(node->lhs, "realloc")) {
                    if (!node->args || !node->args->next)
                        error_tok(vm, node->tok,
                                  "realloc requires ptr and size arguments");
                    reset_temp_regs();
                    Node *re_args[] = {node->args, node->args->next};
                    int   re_regs[] = {REG_A0, REG_A1};
                    gen_args_to_regs(vm, re_args, 2, re_regs);
                    emit(vm, REALC);
                    if (dest_reg != REG_A0)
                        emit_mov3(vm, dest_reg, REG_A0);
                    return;
                }
                // aligned_alloc (C11/C23) routes through the VM
                // heap's alignment-aware allocator (MALCA) so their
                // allocations are VM heap blocks with full heap safety coverage
                // (canaries, bounds/UAF/type checks, leak detection, tagging),
                // mirroring malloc/calloc/realloc/free above. Before this, they
                // fell through to the host allocator via FFI: not a crash (MFRE
                // already falls back to host free() for non-VM-heap pointers),
                // but heap safety silently didn't apply to them.
                if (is_extern_func_name(node->lhs, "aligned_alloc")) {
                    if (!node->args || !node->args->next)
                        error_tok(vm, node->tok,
                                  "aligned_alloc requires alignment and size "
                                  "arguments");
                    reset_temp_regs();
                    Node *aa_args[] = {node->args->next, node->args};
                    int   aa_regs[] = {REG_A0, REG_A1}; // size, alignment
                    gen_args_to_regs(vm, aa_args, 2, aa_regs);
                    emit(vm, MALCA);
                    if (dest_reg != REG_A0)
                        emit_mov3(vm, dest_reg, REG_A0);
                    return;
                }
            }

            // The call overwrites every temporary, so none holds a live value.
            reset_temp_regs();

            // Check for FFI call - foreign functions use register-based calling
            // convention with operand-based metadata (ffi_idx, nargs,
            // double_arg_mask)
            int ffi_idx = -1;
            if (node->lhs->kind == ND_VAR && node->lhs->var->is_function) {
                ffi_idx = ffi_index_for_callee(vm, node->lhs->var);
            }

            if (ffi_idx >= 0) {
                // FFI call: args are stored as source-order 64-bit slots.
                // Slots 0-7 use REG_A0-A7; slots 8+ are pushed on the VM stack.
                reset_temp_regs();

                bool ffi_is_variadic_call =
                    node->func_ty && node->func_ty->is_variadic;
                int ffi_fixed_param_count = 0;
                if (ffi_is_variadic_call) {
                    for (Type *p = node->func_ty->params; p; p = p->next)
                        ffi_fixed_param_count++;
                }

                // Count arguments and compute double_arg_mask/float_arg_mask
                int      nargs           = 0;
                uint64_t double_arg_mask = 0;
                uint64_t float_arg_mask  = 0;
                for (Node *arg = node->args; arg; arg = arg->next) {
                    bool ffi_arg_is_vararg =
                        ffi_is_variadic_call && nargs >= ffi_fixed_param_count;
                    if (is_flonum(arg->ty)) {
                        if (nargs >= 64)
                            error_tok(vm, arg->tok,
                                      "too many floating-point FFI arguments");
                        if (arg->ty->kind == TY_FLOAT) {
                            float_arg_mask |= (1ULL << nargs);
                        } else if (arg->ty->kind == TY_LDOUBLE &&
                                   ffi_arg_is_vararg) {
                            // a `long double` in the variadic tail is
                            // marshalled as a real host `long double`
                            // (ffi_type_longdouble in
                            // cccc_call_native_function) so a variadic host
                            // callee -- glibc's printf %Lf, where `long double`
                            // is 80-bit x87 on Linux/x86-64
                            // -- reads the correct width. Encoded as BOTH mask
                            // bits set, an otherwise-impossible combination, to
                            // avoid a bytecode-encoding change. A `long double`
                            // in a FIXED parameter position deliberately keeps
                            // plain double marshalling: every ...l libc binding
                            // (sqrtl -> sqrt, ...) is a double-precision shim
                            //, so widening there would hand a host
                            // function 16 bytes where it expects 8.
                            float_arg_mask  |= (1ULL << nargs);
                            double_arg_mask |= (1ULL << nargs);
                        } else {
                            double_arg_mask |= (1ULL << nargs);
                        }
                    } else if (is_float16(arg->ty)) {
                        if (ffi_arg_is_vararg)
                            error_tok(vm, arg->tok,
                                      "_Float16 arguments through variadic FFI "
                                      "calls are not supported");
                        if (nargs >= 64)
                            error_tok(vm, arg->tok,
                                      "too many floating-point FFI arguments");
                        // A half rides in the low 16 bits of a float argument.
                        float_arg_mask |= (1ULL << nargs);
                    } else if (is_complex(arg->ty) && ffi_arg_is_vararg) {
                        error_tok(vm, arg->tok,
                                  "complex arguments through variadic FFI "
                                  "calls are not supported");
                    }
                    nargs++;
                }

                // Collect args into array for indexed access
                Node **arg_array = NULL;
                if (nargs > 0) {
                    arg_array = calloc(nargs, sizeof(Node *));
                    if (!arg_array)
                        error("out of memory");
                    int idx = 0;
                    for (Node *a = node->args; a; a = a->next) {
                        arg_array[idx++] = a;
                    }
                }

                int num_stack_args = (nargs > 8) ? (nargs - 8) : 0;

                // Push overflow args (8+) right-to-left so vm->sp[0] is arg 8.
                for (int i = nargs - 1; i >= 8; i--) {
                    Node *arg = arg_array[i];
                    if (is_zero_size_aggregate(arg->ty)) {
                        gen_zero_size_arg(vm, arg, REG_T0);
                    } else if (is_flonum(arg->ty)) {
                        int fs = gen_flonum_arg_to_scratch(vm, arg);
                        emit_rr(vm, fop_for_type(arg->ty, FR2R), REG_T0, fs);
                        free_temp_reg(fs);
                    } else if (is_complex(arg->ty)) {
                        gen_complex_arg_ptr(vm, arg, REG_T0);
                    } else {
                        gen_expr(vm, arg, REG_T0);
                    }
                    emit_psh3(vm, REG_T0);
                }

                // Check which register arguments contain function calls (to
                // handle clobbering). Nested FFI calls will clobber REG_A0-A7.
                bool *arg_has_call =
                    calloc(nargs > 0 ? nargs : 1, sizeof(bool));
                if (!arg_has_call)
                    error("out of memory");
                for (int i = 0; i < nargs; i++) {
                    arg_has_call[i] = contains_funcall(arg_array[i]);
                }

                // Evaluate source slots 0-7 into REG_A0-A7.
                // CRITICAL: If arg[i] contains a function call, it will clobber
                // REG_A0-A7. We must save any previous args before evaluating
                // such an arg.
                int saved_reg_count = 0;
                for (int i = 0; i < nargs && i < 8; i++) {
                    Node *arg = arg_array[i];

                    // Before evaluating this arg, check if it contains a
                    // function call. If so, save all previously-evaluated arg
                    // registers.
                    if (arg_has_call[i] && i > 0) {
                        for (int j = i - 1; j >= 0; j--) {
                            emit_psh3(vm, REG_A0 + j);
                        }
                        saved_reg_count = i;
                    }

                    if (is_zero_size_aggregate(arg->ty)) {
                        gen_zero_size_arg(vm, arg, REG_A0 + i);
                    } else if (is_flonum(arg->ty)) {
                        int fs = gen_flonum_arg_to_scratch(vm, arg);
                        emit_rr(vm, fop_for_type(arg->ty, FR2R), REG_A0 + i,
                                fs);
                        free_temp_reg(fs);
                    } else if (is_complex(arg->ty)) {
                        gen_complex_arg_ptr(vm, arg, REG_A0 + i);
                    } else {
                        gen_expr(vm, arg, REG_A0 + i);
                    }

                    // After evaluating this arg, if we saved previous regs,
                    // restore them now.
                    if (arg_has_call[i] && saved_reg_count > 0) {
                        for (int j = 0; j < saved_reg_count; j++) {
                            emit_pop3(vm, REG_A0 + j);
                        }
                        saved_reg_count = 0;
                    }
                }

                free(arg_has_call);
                if (arg_array)
                    free(arg_array);

                // Emit CALLF (or skip if pure/const and result unused).
                Obj *ffi_fn =
                    (node->lhs->kind == ND_VAR) ? node->lhs->var : NULL;
                bool skip_dead_callf =
                    dest_reg == REG_ZERO && ffi_fn &&
                    (ffi_fn->is_pure || ffi_fn->is_func_const);
                if (!skip_dead_callf) {
                    ForeignFunc *ff = &vm->compiler.ffi_table[ffi_idx];
                    if (ff->is_dynamic_placeholder) {
                        int sig =
                            cc_ffi_sig_for_call(vm, node->func_ty, node->args);
                        if (sig) {
                            const char *why =
                                vm->compiler.ffi_sigs[sig - 1]->reject;
                            if (why && !vm->compiler.native_mode)
                                error_tok(vm, node->tok, "%s", why);
                            ff->sig = sig;
                        }
                        if (!vm->compiler.native_mode)
                            cc_ffi_warn_converted_functions(vm, node->args,
                                                            ff->name);
                    }
                    emit(vm, CALLF);
                    emit_word(vm, ffi_idx);
                    emit_word(vm, nargs);
                    emit_i64(vm, (long long)double_arg_mask);
                    emit_i64(vm, (long long)float_arg_mask);
                    if (dest_reg != REG_ZERO)
                        emit_normalize_scalar(vm, node->ty, REG_A0);
                }

                if (num_stack_args > 0) {
                    emit_with_arg(vm, ADJ, num_stack_args);
                }

                // Noreturn functions never return — trap if execution continues
                if (node->func_ty->is_noreturn) {
                    emit(vm, BTRAP);
                    return;
                }

                // Reset temp regs after call (caller-saved clobber).
                reset_temp_regs();

                // Result in REG_A0/FREG_A0
                if (is_float16(node->ty)) {
                    // Comes back as a float whose low 16 bits are the half.
                    if (dest_reg != REG_ZERO) {
                        emit_rr(vm, FR2R_F32, dest_reg, FREG_A0);
                        emit_rr(vm, ZX2, dest_reg, dest_reg);
                    }
                } else if (is_flonum(node->ty)) {
                    if (dest_reg != FREG_A0) {
                        emit_fmov3(vm, dest_reg, FREG_A0);
                    }
                } else {
                    if (dest_reg != REG_A0) {
                        emit_mov3(vm, dest_reg, REG_A0);
                    }
                }
                return;
            }

            // Internal function call: evaluate arguments
            // For variadic functions, varargs (including doubles) go to integer
            // registers so ENT3 can spill them to stack for va_arg to read

            // Check if we're calling a nested function - need to pass static
            // link
            bool calling_nested =
                (node->lhs->kind == ND_VAR && node->lhs->var->is_function &&
                 node->lhs->var->is_nested);
            int static_link_offset =
                calling_nested ? 1 : 0; // Reserve A0 for static link

            // An unprototyped callee keeps the fixed-param convention.
            bool is_variadic_call = node->func_ty &&
                                    node->func_ty->is_variadic &&
                                    !node->func_ty->is_unprototyped;
            int fixed_param_count = 0;
            if (is_variadic_call) {
                for (Type *p = node->func_ty->params; p; p = p->next) {
                    fixed_param_count++;
                }
            }

            // Count total args and collect into array for indexed access
            int      nargs                = 0;
            uint64_t call_double_arg_mask = 0;
            uint64_t call_float_arg_mask  = 0;
            uint64_t call_half_arg_mask   = 0;
            for (Node *a = node->args; a; a = a->next) {
                bool call_arg_is_vararg =
                    is_variadic_call && nargs >= fixed_param_count;
                if (is_float16(a->ty)) {
                    if (nargs >= 64)
                        error_tok(
                            vm, a->tok,
                            "too many floating-point native-call arguments");
                    call_half_arg_mask |= (1ULL << nargs);
                } else if (is_flonum(a->ty)) {
                    if (nargs >= 64)
                        error_tok(
                            vm, a->tok,
                            "too many floating-point native-call arguments");
                    // Variadic tail args are promoted float->double by the
                    // parser, so a TY_FLOAT arg here is always a fixed
                    // parameter.
                    if (a->ty->kind == TY_FLOAT) {
                        call_float_arg_mask |= (1ULL << nargs);
                    } else if (a->ty->kind == TY_LDOUBLE &&
                               call_arg_is_vararg) {
                        // BOTH bits set == `long double` variadic tail
                        // arg -- widened to a real host `long double` at the
                        // FFI boundary. See the CALLF emitter above for the
                        // full rationale (fixed params stay double).
                        call_float_arg_mask  |= (1ULL << nargs);
                        call_double_arg_mask |= (1ULL << nargs);
                    } else {
                        call_double_arg_mask |= (1ULL << nargs);
                    }
                }
                nargs++;
            }

            Node **arg_array = NULL;
            if (nargs > 0) {
                arg_array = calloc(nargs, sizeof(Node *));
                if (!arg_array)
                    error("out of memory");
                int idx = 0;
                for (Node *a = node->args; a; a = a->next) {
                    arg_array[idx++] = a;
                }
            }

            // Calculate how many args go on stack (args 8+)
            int num_stack_args = (nargs > 8) ? (nargs - 8) : 0;

            // for an indirect call whose callee expression itself
            // contains a call (e.g. `((int(*)(int,int))dlsym(h,"f"))(a,b)`),
            // evaluating the callee AFTER staging args into REG_A0-A7 (the old
            // order, below) lets the nested call clobber those registers --
            // op_ENT3_fn only saves bp, not the register file, so a temp
            // register isn't safe across it either. Overflow args (8+) are
            // pushed straight to the stack, not through REG_A0-A7, so they
            // aren't at risk -- only the register-arg staging loop below is.
            // Direct calls (node->lhs is a known Obj*) are unaffected -- they
            // never evaluate node->lhs at all.
            // A call to a missing weak function goes through its null address,
            // so it fails when reached rather than when compiled.
            bool direct = node->lhs->kind == ND_VAR &&
                          node->lhs->var->is_function &&
                          !cc_is_weak_undefined(vm, node->lhs->var);
            bool is_indirect_call = !direct;
            bool hoist_callee =
                is_indirect_call && nargs > 0 && contains_funcall(node->lhs);

            // Push overflow args (8+) right-to-left BEFORE register args
            // Stack grows downward, so push last arg first
            // After all pushes and CALL, these will be at bp[+2], bp[+3], etc.
            if (num_stack_args > 0) {
                for (int j = nargs - 1; j >= 8; j--) {
                    Node *arg = arg_array[j];
                    if (is_zero_size_aggregate(arg->ty)) {
                        gen_zero_size_arg(vm, arg, REG_T0);
                        emit_psh3(vm, REG_T0);
                    } else if (is_flonum(arg->ty)) {
                        // Float arg: evaluate to a temp-numbered float scratch
                        // (not FREG_A0 -- see gen_flonum_arg_to_scratch),
                        // move bits to int reg, push
                        int freg = gen_flonum_arg_to_scratch(vm, arg);
                        emit_rr(vm, fop_for_type(arg->ty, FR2R), REG_T0,
                                freg); // Move bits to REG_T0
                        free_temp_reg(freg);
                        emit_psh3(vm, REG_T0);
                    } else if (is_complex(arg->ty)) {
                        gen_complex_arg_ptr(vm, arg, REG_T0);
                        emit_psh3(vm, REG_T0);
                    } else {
                        // Integer/pointer arg: evaluate to temp reg, push
                        gen_expr(vm, arg, REG_T0);
                        emit_psh3(vm, REG_T0);
                    }
                }
            }

            emit_mark_stack_args(vm, node->func_ty, num_stack_args);

            // spill the callee now -- after the overflow-arg pushes
            // (which op_CALLN_fn reads via vm->sp[i-8], so nothing may
            // intervene between them and CALLN except a strictly-balanced
            // push/pop) but before the register-arg staging loop the callee's
            // own call would clobber.
            int hoisted_callee_reg = -1;
            if (hoist_callee) {
                hoisted_callee_reg = alloc_temp_reg();
                gen_expr(vm, node->lhs, hoisted_callee_reg);
                emit_psh3(vm, hoisted_callee_reg);
                free_temp_reg(hoisted_callee_reg);
            }

            // Check which arguments contain function calls (to handle register
            // clobbering)
            bool *arg_has_call = calloc(nargs, sizeof(bool));
            if (!arg_has_call && nargs > 0)
                error("out of memory");
            for (int i = 0; i < nargs; i++) {
                arg_has_call[i] = contains_funcall(arg_array[i]);
            }

            // Now evaluate first 8 args into registers
            // CRITICAL: If arg[i] contains a function call, it will clobber
            // REG_A0-A7. We must save any previous args before evaluating such
            // an arg. For nested function calls, reserve A0 for static link
            int  int_arg_idx = static_link_offset; // Start at 1 if calling
                                                   // nested (A0 = static_link)
            int  float_arg_idx       = 0;
            int  saved_int_count     = 0;          // How many int regs we saved
            int  saved_float_count   = 0; // How many float regs we saved
            bool float_arg_is_f32[8] = {0};

            for (int i = 0; i < nargs && i < 8; i++) {
                Node *arg       = arg_array[i];
                bool  is_vararg = is_variadic_call && (i >= fixed_param_count);

                // Before evaluating this arg, check if it contains a function
                // call. If so, save all previously-evaluated arg registers to
                // the stack.
                if (arg_has_call[i] && (int_arg_idx > 0 || float_arg_idx > 0)) {
                    // Push int regs in reverse order (so we pop in correct
                    // order later)
                    for (int j = int_arg_idx - 1; j >= 0; j--) {
                        emit_psh3(vm, REG_A0 + j);
                    }
                    saved_int_count = int_arg_idx;

                    // Push float regs: convert to int bits, push
                    for (int j = float_arg_idx - 1; j >= 0; j--) {
                        emit_rr(vm, float_arg_is_f32[j] ? FR2R_F32 : FR2R,
                                REG_T0, FREG_A0 + j);
                        emit_psh3(vm, REG_T0);
                    }
                    saved_float_count = float_arg_idx;
                }

                if (is_zero_size_aggregate(arg->ty)) {
                    if (int_arg_idx < 8) {
                        gen_zero_size_arg(vm, arg, REG_A0 + int_arg_idx);
                        int_arg_idx++;
                    }
                } else if (is_flonum(arg->ty)) {
                    if (is_vararg) {
                        // Variadic double: put in integer register (as bit
                        // pattern) ENT3 will spill REG_A* to stack; va_arg
                        // reads from stack
                        if (int_arg_idx < 8) {
                            // Generate double value into a temp-numbered float
                            // scratch (not FREG_A0 -- see
                            // gen_flonum_arg_to_scratch), then move bits
                            // to int reg
                            int freg = gen_flonum_arg_to_scratch(vm, arg);
                            // Move double bits from freg to int reg
                            // (bit-pattern, not conversion)
                            emit_rr(vm, FR2R, REG_A0 + int_arg_idx, freg);
                            free_temp_reg(freg);
                            int_arg_idx++;
                        }
                    } else {
                        // Fixed param double: evaluate into a temp-numbered
                        // float scratch, then move into place with FMOV3
                        // (writes only fregs[], can never clobber a live int
                        // arg register).
                        if (float_arg_idx < 8) {
                            int freg = gen_flonum_arg_to_scratch(vm, arg);
                            emit_fmov3(vm, FREG_A0 + float_arg_idx, freg);
                            free_temp_reg(freg);
                            float_arg_is_f32[float_arg_idx] =
                                arg->ty->kind == TY_FLOAT;
                            float_arg_idx++;
                        }
                    }
                } else if (is_complex(arg->ty)) {
                    if (int_arg_idx < 8) {
                        gen_complex_arg_ptr(vm, arg, REG_A0 + int_arg_idx);
                        int_arg_idx++;
                    }
                } else {
                    // Integer/pointer argument - always goes in integer
                    // register
                    if (int_arg_idx < 8) {
                        gen_expr(vm, arg, REG_A0 + int_arg_idx);
                        int_arg_idx++;
                    }
                }

                // After evaluating this arg, if we saved previous regs, restore
                // them now. This ensures all arg regs have correct values after
                // each step.
                if (arg_has_call[i] &&
                    (saved_int_count > 0 || saved_float_count > 0)) {
                    // Restore float regs (were pushed last, pop first)
                    for (int j = 0; j < saved_float_count; j++) {
                        emit_pop3(vm, REG_T0);
                        emit_rr(vm, float_arg_is_f32[j] ? R2FR_F32 : R2FR,
                                FREG_A0 + j, REG_T0);
                    }
                    // Restore int regs
                    for (int j = 0; j < saved_int_count; j++) {
                        emit_pop3(vm, REG_A0 + j);
                    }
                    saved_int_count   = 0;
                    saved_float_count = 0;
                }
            }

            free(arg_has_call);

            if (arg_array)
                free(arg_array);

            // For nested function calls, set up REG_A0 with static link
            // The static link is the callee's parent's frame pointer
            if (calling_nested) {
                Obj *callee        = node->lhs->var;
                Obj *callee_parent = obj_fn(callee)->parent_fn;
                Obj *current_fn    = vm->compiler.current_fn;

                // Determine the static link value based on relationship
                // Static-link/bp passing for nested calls is compiler-internal
                // ABI plumbing, not a user-visible &local: skip
                // recording.
                if (callee_parent == current_fn) {
                    // Calling our own nested function - pass our bp
                    emit_lea3(vm, REG_A0,
                              0); // LEA3 with offset 0 = current bp
                } else if (current_fn && current_fn->is_block) {
                    // The descriptor does not store the enclosing frame.
                    error_tok(vm, node->tok, CC_BLOCK_CALLS_NESTED,
                              callee->name);
                } else if (current_fn && current_fn->is_nested) {
                    // We're nested and calling a sibling or parent's nested
                    // function Walk our static chain to find callee's parent's
                    // bp
                    Obj *static_link = find_static_link_var(current_fn);
                    if (static_link) {
                        emit_lea3(vm, REG_A0, static_link->offset);
                        emit_rr(vm, LDR_D, REG_A0, REG_A0);
                        // Walk chain if needed.
                        int hop = static_link_hop_bytes(vm);
                        for (Obj *fn = obj_fn(current_fn)->parent_fn;
                             fn && fn != callee_parent; fn = obj_fn(fn)->parent_fn) {
                            // residual (tracked separately, not fixed
                            // here): this hop reads `fn`'s own __static_link
                            // slot expecting the next ancestor's bp -- true
                            // for a genuine nested function, but a block's
                            // own slot holds its descriptor pointer instead
                            // (emit_static_chain_var_addr, codegen_addr.c,
                            // has the fix for a plain VARIABLE read through
                            // a block ancestor; a CALL to a nested function
                            // whose parent sits beyond a block ancestor has
                            // no equivalent -- it would need the block's
                            // *enclosing frame*, which a heap-copied block's
                            // descriptor deliberately never stores). Reject
                            // with a diagnostic instead of silently chasing
                            // descriptor bytes as a frame pointer.
                            if (fn->is_block)
                                error_tok(vm, node->tok,
                                          "calling a nested function whose "
                                          "parent is beyond a block ancestor "
                                          "is not supported");
                            emit_addi3(vm, REG_A0, REG_A0, hop);
                            emit_rr(vm, LDR_D, REG_A0, REG_A0);
                        }
                    } else {
                        // Fallback: use current bp
                        emit_lea3(vm, REG_A0, 0);
                    }
                } else {
                    // Fallback: use current bp (shouldn't happen if parser is
                    // correct)
                    emit_lea3(vm, REG_A0, 0);
                }
            }

            // Call function
            if (direct) {
                Obj *fn = node->lhs->var;
                if (is_tail) {
                    // Record callee; ND_RETURN emits CALLT + patch after
                    // cleanup. If inlining/builtins fired earlier and we never
                    // reach here, pending_tail_callee stays NULL and ND_RETURN
                    // falls back to LEV3.
                    vm->compiler.pending_tail_callee = fn;
                } else {
                    // Dead-call elimination: skip a call to an explicitly
                    // pure/const-attributed function whose result is unused.
                    // Arguments were already evaluated above, so their side
                    // effects still run.
                    bool skip_dead_call = dest_reg == REG_ZERO &&
                                          (fn->is_pure || fn->is_func_const);
                    if (!skip_dead_call) {
                        emit(vm, CALL);
                        Pc patch            = emit_word_ptr(vm);
                        vm->text_seg[patch] = 0; // Will be patched later

                        // Record call patch location for later resolution
                        PATCH_GROW(vm, call_patches, num_call_patches,
                                   call_patches_cap);
                        vm->compiler.call_patches[vm->compiler.num_call_patches]
                            .location = patch;
                        vm->compiler.call_patches[vm->compiler.num_call_patches]
                            .function = fn;
                        vm->compiler.call_patches[vm->compiler.num_call_patches]
                            .tok = node->tok;
                        vm->compiler.num_call_patches++;
                    }
                }
            } else {
                // Indirect call - function pointer in register.
                // Evaluate the fn-ptr expression unconditionally (it may have
                // side effects, e.g. table[i++]).  Only skip the dispatch when
                // the callee's function type is annotated pure/const and the
                // result is unused.
                int r_fn = alloc_temp_reg();
                if (hoist_callee) {
                    // already evaluated and spilled above, before any arg
                    // register was staged -- pop it back now instead of
                    // re-evaluating (which would run its side effects, e.g. the
                    // dlsym() call, a second time).
                    emit_pop3(vm, r_fn);
                } else {
                    gen_expr(vm, node->lhs, r_fn);
                }
                bool skip_dead_calln =
                    dest_reg == REG_ZERO && node->func_ty &&
                    (node->func_ty->is_pure || node->func_ty->is_func_const);
                if (!skip_dead_calln) {
                    // Meta word (InstrWord = uint32_t) layout: bits 0-14 nargs,
                    // bit 15 returns_half (_Float16: its bits in an integer
                    // register, passed to a host as a float),
                    // bit 16 returns_double, bit 17 returns_float, bit 18
                    // is_variadic, bits 19-31 fixed_param_count (13 bits, up to
                    // 8191 fixed params) (lets op_CALLN_fn tell
                    // fixed flonum params (FREG_A0+) from variadic-tail doubles
                    // (bit-pattern in REG_A0+, matching the internal-call ABI
                    // above) and select ffi_prep_cif_var for the callee).
                    emit(vm, CALLN);
                    emit_word(vm, ENCODE_R(r_fn) |
                                      ((InstrWord)cc_scalar_ext_code(node->ty)
                                       << CALLN_EXT_SHIFT));
                    emit_word(
                        vm,
                        ((InstrWord)(node->ty->kind == TY_FLOAT ? 0
                                     : is_flonum(node->ty)      ? 1
                                                                : 0)
                         << 16) |
                            ((InstrWord)(node->ty->kind == TY_FLOAT ? 1 : 0)
                             << 17) |
                            ((InstrWord)(is_variadic_call ? 1 : 0) << 18) |
                            ((InstrWord)(fixed_param_count & 0x1FFF) << 19) |
                            ((InstrWord)(is_float16(node->ty) ? 1 : 0) << 15) |
                            (InstrWord)(nargs & 0x7FFF));
                    emit_i64(vm, (long long)call_double_arg_mask);
                    emit_i64(vm, (long long)call_float_arg_mask);
                    emit_i64(vm, (long long)call_half_arg_mask);
                    emit_word(vm,
                              cc_ffi_sig_for_call(vm, node->func_ty,
                                                  node->args));
                }
                free_temp_reg(r_fn);
            }

            // Clean up stack args pushed before the call
            if (num_stack_args > 0) {
                emit_with_arg(vm, ADJ, num_stack_args);
            }

            // Noreturn functions never return — trap if execution continues
            if (node->func_ty->is_noreturn) {
                emit(vm, BTRAP);
                return;
            }

            // Function calls clobber all temp registers (caller-saved)
            // Reset allocator so caller will recompute any addresses it needs.
            reset_temp_regs();

            // Note: With runtime return buffer rotation (RETBUF opcode),
            // chained calls like f(g(), h()) automatically get different
            // buffers for g() and h()'s results. No caller-side copy is needed.

            // Result in REG_A0/FREG_A0
            if (is_flonum(node->ty)) {
                if (dest_reg != FREG_A0) {
                    emit_fmov3(vm, dest_reg, FREG_A0);
                }
            } else {
                if (dest_reg != REG_A0) {
                    emit_mov3(vm, dest_reg, REG_A0);
                }
            }
            return;
        }

        // ND_MEMZERO: zero-clear a local variable's storage region.
        // Emitted as the first operand of the ND_COMMA produced by
        // lvar_initializer for partial aggregate initialisers (e.g. `T arr[N] =
        // {0}`), and by var_definition's VLA initializer path for a
        // partial VLA brace initializer.  The MSET opcode mirrors MCPY:
        // dest=REG_A0, count=REG_A2.
        //
        // __block variables: their stack slot (bp+offset) holds an 8-byte heap
        // pointer written by the function prologue; a blind MSET of
        // var->ty->size bytes at the slot would corrupt the pointer.  Instead,
        // dereference the slot to obtain the heap cell address and zero through
        // that — mirroring gen_addr's normal-local block path.  This ensures
        // that `__block T arr[N] = {partial}` correctly zeroes the unspecified
        // elements in the heap cell.
        //
        // TY_VLA (defect D): the frame slot holds the alloca'd data
        // pointer, same shape as the __block case above, so it's dereferenced
        // the same way. A VLA and a __block variable can't currently coincide
        // (no __block VLA is reachable through the parser), so the two arms are
        // mutually exclusive by construction; asserted rather than silently
        // preferring one if that ever changes. The byte count is NOT
        // var->ty->size -- that's TY_VLA's placeholder constant (vla_of()) --
        // it's the runtime value var_definition() stashed in node->rhs (a
        // ND_VAR read of ty->vla_size, the same Obj the preceding alloca() call
        // was sized from).
        case ND_MEMZERO:
            // Compiler-internal zero-init of the var's own storage: the address
            // is consumed synchronously by the MSET below and never survives
            // beyond it.
            // A __block VLA is not reachable through the parser today, so the
            // is_block_var and TY_VLA slot-dereference paths below have never
            // been decided against each other -- hard-error rather than
            // silently letting branch order guess (an `assert` would instead
            // vanish under -DNDEBUG, e.g. the `release` build target, src/
            // build.c's make_cccc_exe_named_opt, leaving this exact case
            // silently mis-zeroed in a release binary).
            if (node->var->is_block_var && node->var->ty->kind == TY_VLA)
                error_tok(
                    vm, node->tok,
                    "internal error: __block VLA zero-init is not "
                    "implemented (unreachable through the current parser)");
            if (node->var->is_block_var || node->var->ty->kind == TY_VLA) {
                emit_lea3(vm, REG_A0,
                          node->var->offset);          // &stack slot
                emit_rr(vm, LDR_D, REG_A0, REG_A0);    // heap ptr -> A0
            } else {
                emit_lea3_var(vm, REG_A0, node->var);  // storage -> A0
            }
            if (node->rhs) {
                reset_temp_regs();
                gen_expr(vm, node->rhs, REG_A2); // runtime byte count -> A2
            } else {
                emit_li3(vm, REG_A2, node->var->ty->size); // byte count -> A2
            }
            emit(vm, MSET);
            emit_mem_shadow(vm, CHKT3_MODE_MSET);
            return;

        case ND_LOGAND:
        case ND_LOGOR: {
            // Reuse dest_reg as the branch scratch to avoid O(depth) register
            // accumulation for deeply nested chains (gap). The zero
            // register discards writes, so a discarded value needs a real temp
            // for the tests to read back.
            int r_cond = (dest_reg == REG_ZERO) ? alloc_temp_reg() : dest_reg;
            mark_temp_reg_used(r_cond);
            PatchList to_false = {0};
            gen_branch(vm, node, false, r_cond, &to_false);
            if (r_cond != dest_reg)
                free_temp_reg(r_cond);

            if (dest_reg == REG_ZERO) {
                patch_list_resolve(vm, &to_false, vm->text_ptr + 1);
                return;
            }
            emit_li3(vm, dest_reg, 1);
            emit(vm, JMP);
            Pc jmp_end = emit_word_ptr(vm);
            patch_list_resolve(vm, &to_false, vm->text_ptr + 1);
            emit_li3(vm, dest_reg, 0);
            vm->text_seg[jmp_end] = vm->text_ptr + 1;
            return;
        }

        case ND_STMT_EXPR: {
            // Statement expression ({ stmt; expr })
            // Generate all statements, result of last expression goes to
            // dest_reg
            for (Node *n = node->body; n; n = n->next) {
                if (!n->next && n->kind == ND_EXPR_STMT && n->lhs) {
                    // Last statement - evaluate and keep result
                    gen_expr(vm, n->lhs, dest_reg);
                } else {
                    gen_stmt(vm, n);
                }
            }
            return;
        }

        case ND_VA_NAMED_COUNT: {
            // <stdarg.h>'s va_start: count of named parameters, the same list
            // ENT3 spills. An unprototyped definition is flagged variadic too.
            Obj *cur = vm->compiler.current_fn;
            if (!cur || !cur->ty || !cur->ty->is_variadic ||
                cur->ty->is_unprototyped)
                error_tok(vm, node->tok,
                          "'va_start' used in function with fixed arguments");
            int named = 0;
            if (node->val) {
                emit_li3(vm, dest_reg, frame_canary_bias(vm));
                return;
            }
            for (Obj *p = obj_fn(cur)->params; p; p = p->next)
                named++;
            emit_li3(vm, dest_reg, named);
            return;
        }

        case ND_FRAME_ADDR:
            // __builtin_frame_address(0) - returns current base pointer
            // LEA3 with offset 0 loads bp + 0 = bp into dest_reg
            emit_lea3(vm, dest_reg, 0);
            return;

        case ND_RETURN_ADDR:
            // __builtin_return_address(n) - returns return address n frames up
            // as void* Emits RETADDR opcode which walks the saved-bp chain at
            // runtime and bounds-checks each step.  Returns NULL past the
            // outermost frame.
            emit_ri(vm, RETADDR, dest_reg, node->val);
            return;

        case ND_DYNOBJ_SIZE: {
            // __builtin_dynamic_object_size(ptr, type) — runtime heap size
            // lookup. Evaluate the pointer into a temp register, then emit
            // DYNOBJSZ which reads the block's requested size for VM heap base
            // pointers.
            int ptr_reg = alloc_temp_reg();
            if (!node->member) {
                gen_expr(vm, node->lhs, ptr_reg);
                emit_rri(vm, DYNOBJSZ, dest_reg, ptr_reg, node->val);
                free_temp_reg(ptr_reg);
                return;
            }
            // Subobject query: pass the offset into the member too.
            gen_expr(vm, node_ctl(node)->cond, ptr_reg);
            emit_psh3(vm, ptr_reg);
            int off_reg = alloc_temp_reg();
            gen_expr(vm, node->rhs, off_reg);
            mark_temp_reg_used(off_reg);
            mark_temp_reg_used(ptr_reg);
            emit_pop3(vm, ptr_reg);
            emit_rrr(vm, ADD3, ptr_reg, ptr_reg, off_reg);
            emit_rrrs_i(vm, DYNOBJSZ, dest_reg, ptr_reg, off_reg, 0,
                        node->val | DYNOBJSZ_SUBOBJECT |
                            ((long long)node->member->ty->size << 8));
            free_temp_reg(off_reg);
            free_temp_reg(ptr_reg);
            return;
        }

        case ND_BITOP: {
            // Bit-manipulation builtins: val = (op_selector<<8) | bit_width
            int bitop_op    = (int)(node->val >> 8);
            int bitop_width = (int)(node->val & 0xFF);
            int bitop_tmp   = alloc_temp_reg();
            gen_expr(vm, node->lhs, bitop_tmp);
            switch (bitop_op) {
                case 0:   // CLZ
                    emit_rri(vm, CLZ, dest_reg, bitop_tmp, bitop_width);
                    break;
                case 1:   // CTZ
                    emit_rri(vm, CTZ, dest_reg, bitop_tmp, bitop_width);
                    break;
                case 2:   // POPCOUNT
                    emit_rr(vm, POPCOUNT, dest_reg, bitop_tmp);
                    break;
                case 3: { // PARITY = popcount & 1
                    int parity_tmp = alloc_temp_reg();
                    emit_rr(vm, POPCOUNT, dest_reg, bitop_tmp);
                    emit_li3(vm, parity_tmp, 1);
                    emit_rrr(vm, AND3, dest_reg, dest_reg, parity_tmp);
                    free_temp_reg(parity_tmp);
                    break;
                }
                case 4: // FFS
                    emit_rri(vm, FFS, dest_reg, bitop_tmp, bitop_width);
                    break;
                case 5: // BSWAP (bitop_width is byte-width)
                    emit_rri(vm, BSWAP, dest_reg, bitop_tmp, bitop_width);
                    break;
                default:
                    error_tok(vm, node->tok,
                              "codegen: unknown ND_BITOP selector %d",
                              bitop_op);
            }
            free_temp_reg(bitop_tmp);
            return;
        }

        case ND_OVERFLOW_ARITH: {
            // IOVFL leaves the flag in A0 and the value in A1; a value over 64
            // bits, operand or result, is its address.
            Type *ops[] = {node->lhs->ty, node->rhs->ty};
            Type *ty    = unqualified(vm, node_atom(node)->cas_addr->ty->base);
            gen_operands_to_arg_regs(
                vm, (Node *[]){node->lhs, node->rhs, node_atom(node)->cas_addr},
                3);
            for (int i = 0; i < 2; i++) {
                if (!is_wide_bitint(ops[i]))
                    continue;
                if (vm->flags & CCCC_POINTER_CHECKS)
                    emit_rr(vm, CHKP3, REG_A0 + i, 0);
                if (vm->flags & CCCC_BOUNDS_CHECKS)
                    emit_rri(vm, CHKD, REG_A0 + i, 0, (long long)ops[i]->size);
            }
            if (is_wide_bitint(ty))
                emit_lea3(vm, REG_A3, alloc_wide_bitint_temp(vm, ty->size / 8));
            emit_with_arg(vm, IOVFL,
                          node->val << 24 | IOVFL_TYPE(ops[0]) << 16 |
                              IOVFL_TYPE(ops[1]) << 8 | IOVFL_TYPE(ty));
            int r_flag = alloc_temp_reg();
            emit_mov3(vm, r_flag, REG_A0);
            emit_store(vm, ty, REG_A1, REG_A2);
            emit_mov3(vm, dest_reg, r_flag);
            free_temp_reg(r_flag);
            return;
        }

        case ND_ALOAD: {
            // rd = *(T*)addr.
            int r_addr = alloc_temp_reg();
            gen_expr(vm, node->lhs, r_addr);
            Type *base_ty = node->lhs->ty->base;
            int   sz      = base_ty->size;
            if (atomic_in_register(base_ty)) {
                long long width_enc =
                    ((long long)sz << 1) | (base_ty->is_unsigned ? 1 : 0) |
                    order_bits(vm, node);
                // ALDR bypasses emit_load_ex, so it carries its own CHKD. No
                // local-frame exemption: the operand is a pointer value, and
                // CHKD no-ops for an address outside the VM heap anyway.
                if (vm->flags & CCCC_BOUNDS_CHECKS)
                    emit_rri(vm, CHKD, r_addr, 0, (long long)sz);
                emit_rri(vm, ALDR, dest_reg, r_addr, width_enc);
            } else {
                emit_race_atomic(vm, base_ty, r_addr, RACE_LOAD, node->atomic_mo);
                // An aggregate's value is its address.
                if (is_struct_or_union(base_ty))
                    emit_mov3(vm, dest_reg, r_addr);
                else
                    emit_load_ex(vm, unqualified(vm, base_ty), dest_reg, r_addr,
                                 atomic_pointer_checked(vm, node->lhs));
            }
            free_temp_reg(r_addr);
            return;
        }

        case ND_ASTORE: {
            // *(T*)addr = val. The result is the stored value.
            int r_val = alloc_temp_reg();
            gen_expr(vm, node->rhs, r_val);
            mark_temp_reg_used(r_val);
            bool addr_has_call = contains_funcall(node->lhs);
            if (addr_has_call)
                emit_psh3(vm, r_val);
            int r_addr = alloc_temp_reg();
            gen_expr(vm, node->lhs, r_addr);
            mark_temp_reg_used(r_addr);
            if (addr_has_call)
                emit_pop3(vm, r_val);
            Type *base_ty = node->lhs->ty->base;
            int   sz      = atomic_value(base_ty)->size;
            if (is_struct_or_union(base_ty)) {
                if (atomic_pointer_checked(vm, node->lhs))
                    emit_rr(vm, CHKP3, r_addr, 0);
                if (vm->flags & CCCC_POINTER_CHECKS &&
                    !addr_is_local_frame(vm, node->rhs))
                    emit_rr(vm, CHKP3, r_val, 0);
                if (vm->flags & CCCC_BOUNDS_CHECKS) {
                    emit_rri(vm, CHKD, r_addr, 0, (long long)sz);
                    emit_rri(vm, CHKD, r_val, 0, (long long)sz);
                }
                emit_race_atomic(vm, base_ty, r_addr, RACE_STORE,
                                 node->atomic_mo);
                emit_mov3(vm, REG_A0, r_addr);
                emit_mov3(vm, REG_A1, r_val);
                emit_li3(vm, REG_A2, sz);
                emit(vm, MCPY);
                emit_mem_shadow(vm, CHKT3_MODE_MCPY);
            } else if (atomic_in_register(base_ty)) {
                long long width_enc =
                    ((long long)sz << 1) | (base_ty->is_unsigned ? 1 : 0) |
                    order_bits(vm, node);
                if (vm->flags & CCCC_BOUNDS_CHECKS)
                    emit_rri(vm, CHKD, r_addr, 0, (long long)sz);
                emit_rri(vm, ASTR, r_val, r_addr, width_enc);
            } else {
                emit_race_atomic(vm, base_ty, r_addr, RACE_STORE, node->atomic_mo);
                emit_store_ex(vm, unqualified(vm, base_ty), r_val, r_addr,
                              atomic_pointer_checked(vm, node->lhs));
            }
            if (dest_reg != r_val)
                emit_mov3(vm, dest_reg, r_val);
            free_temp_reg(r_val);
            free_temp_reg(r_addr);
            return;
        }

        case ND_FENCE:
            // atomic_thread_fence/atomic_signal_fence: no barrier
            // opcode is emitted, deliberately. The VM's GIL is a plain
            // pthread_mutex held for the *entire* vm_eval and released only
            // at explicit blocking cfunc points (save_and_release_gil,
            // src/stdlib/threads.c) -- never between bytecode instructions --
            // so no cross-thread reordering of guest memory accesses is ever
            // observable under the VM, real or apparent. Guest signal
            // handlers don't break this either: they dispatch at safe points
            // via cccc_call_guest_callback (nested vm_eval reentry) rather
            // than asynchronously preempting bytecode, so atomic_signal_fence
            // needs no barrier here either. a native build has no GIL and gets a
            // real __atomic_thread_fence/__atomic_signal_fence instead (see
            // serialize_expr.c's ND_FENCE case) -- that backend is where this
            // matters. The order expression is still evaluated, since C
            // permits it to have side effects (e.g. atomic_thread_fence(f())).
            gen_expr(vm, node->lhs, dest_reg);
            if (!node->val && vm->flags & CCCC_THREAD_SAFETY)
                emit_with_arg(vm, RACEFENCE, node->atomic_mo);
            return;

        case ND_EXCH: {
            // atomic_exchange(obj_ptr, new_val) → old_val
            // Operands in REG_A0 (addr), REG_A1 (new value); result in REG_A0.
            Type *base_ty = node->lhs->ty->base;
            int   sz      = base_ty->size;
            if (!atomic_in_register(base_ty)) {
                long long offset =
                    gen_atomic_object(vm, node, node->lhs, NULL, node->rhs);
                int r_addr = alloc_temp_reg();
                emit_lea3(vm, r_addr, offset);
                if (is_struct_or_union(base_ty))
                    emit_mov3(vm, dest_reg, r_addr);
                else
                    emit_load_ex(vm, unqualified(vm, base_ty), dest_reg, r_addr,
                                 false);
                free_temp_reg(r_addr);
                return;
            }
            long long width_enc =
                ((long long)sz << 1) | (base_ty->is_unsigned ? 1 : 0) |
                order_bits(vm, node);
            gen_operands_to_arg_regs(vm, (Node *[]){node->lhs, node->rhs}, 2);
            // A standalone CHKD ahead of AXCHG: it leaves AXCHG's own operand
            // word alone.
            if (vm->flags & CCCC_BOUNDS_CHECKS)
                emit_rri(vm, CHKD, REG_A0, 0, (long long)sz);
            emit_with_arg(vm, AXCHG, width_enc);
            // old value returned in REG_A0
            if (dest_reg != REG_A0)
                emit_mov3(vm, dest_reg, REG_A0);
            return;
        }

        case ND_CAS: {
            // compare_and_swap(obj_ptr, expected_ptr, desired) → bool
            // Operands: REG_A0 = obj_ptr (T*), REG_A1 = expected_ptr (T*),
            //           REG_A2 = desired (T); result bool in REG_A0.
            Type *base_ty = node_atom(node)->cas_addr->ty->base;
            int   sz      = base_ty->size;
            if (!atomic_in_register(base_ty)) {
                gen_atomic_object(vm, node, node_atom(node)->cas_addr,
                                  node_atom(node)->cas_old,
                                  node_atom(node)->cas_new);
                if (dest_reg != REG_A0)
                    emit_mov3(vm, dest_reg, REG_A0);
                return;
            }
            long long width_enc =
                ((long long)sz << 1) | (base_ty->is_unsigned ? 1 : 0) |
                order_bits(vm, node);
            gen_operands_to_arg_regs(vm,
                                     (Node *[]){node_atom(node)->cas_addr,
                                                node_atom(node)->cas_old,
                                                node_atom(node)->cas_new},
                                     3);

            // ACAS reads and writes through `expected` on failure, so both
            // the object and `expected` are dereferenced.
            if (vm->flags & CCCC_BOUNDS_CHECKS) {
                emit_rri(vm, CHKD, REG_A0, 0, (long long)sz);
                emit_rri(vm, CHKD, REG_A1, 0, (long long)sz);
            }
            emit_with_arg(vm, ACAS, width_enc);
            // bool result in REG_A0
            if (dest_reg != REG_A0)
                emit_mov3(vm, dest_reg, REG_A0);
            return;
        }

        case ND_VLA_PTR:
            // VLA pointer/designator: load the stored pointer value
            // VLAs are implemented by storing a pointer to dynamically
            // allocated memory The pointer itself is a local variable
            if (node->var->is_local) {
                // Slot address only feeds the immediate load below.
                emit_lea3(vm, dest_reg,
                          node->var->offset);          // Address of pointer
                emit_rr(vm, LDR_D, dest_reg,
                        dest_reg);                     // Load the pointer value
            } else {
                error_tok(vm, node->tok, "VLA must be local");
            }
            return;

        case ND_LABEL_VAL: {
            // Label address: &&label (GCC extension for computed goto).
            // Emit LTA3 with a placeholder offset patched once the label is
            // defined. unique_label is set by resolve_goto_labels or, for a
            // reference produced inside a Quote() template, by
            // quote_core's hygienic pass / cc_resolve_body_label_refs. A NULL
            // here means resolution missed it -- patching the raw source name
            // would key the patch on a name no define_label() ever emits (they
            // emit `.L..N`), leaving LTA3 at offset 0 and crashing a later
            // `goto *p`.
            if (!node_ctl(node)->unique_label)
                error_tok(vm, node->tok,
                          "internal error: unresolved label address '&&%s'",
                          node_ctl(node)->label ? node_ctl(node)->label : "?");
            Pc label_addr_loc = emit_lta3(vm, dest_reg, 0);
            add_label_patch(node_ctl(node)->unique_label, label_addr_loc, true);
            return;
        }

        case ND_BLOCK_LITERAL: {
            // Block descriptor layout (stack-allocated in enclosing function's
            // frame):
            //   [0]  = invoke pointer (function address)
            //   [8]  = descriptor byte-size (for Block_copy to know how much to
            //   malloc) [16] = first captured value,
            //   cc_block_capture_offset(block_fn,1)-th
            //          byte = second captured value, ...
            //
            // capture slots are no longer a flat one-word-each array -- a
            // by-value aggregate capture wider than 8 bytes gets a wider slot
            // (cc_block_capture_offset, shared with parse.c so the two files
            // can't drift apart on the layout).
            //
            // Stack allocation (via block_desc_var) gives each function
            // invocation its own descriptor, so multiple calls to the same
            // function return independent block instances without aliasing.

            int  num_captures    = node_misc(node)->num_block_captures;
            long descriptor_size = node_misc(node)->block_desc_var->ty->size;

            // Load address of the pre-allocated stack descriptor slot
            int r_desc = alloc_temp_reg();
            emit_lea3(vm, r_desc, node_misc(node)->block_desc_var->offset);
            frame_range_add_var(vm, node_misc(node)->block_desc_var);
            mark_temp_reg_used(r_desc);

            // Load function address (will be patched later)
            int r_invoke        = alloc_temp_reg();
            Pc  invoke_addr_loc = emit_lta3(vm, r_invoke, 0); // Placeholder

            // Record patch for block function address
            PATCH_GROW(vm, func_addr_patches, num_func_addr_patches,
                       func_addr_patches_cap);
            vm->compiler.func_addr_patches[vm->compiler.num_func_addr_patches]
                .location = invoke_addr_loc;
            vm->compiler.func_addr_patches[vm->compiler.num_func_addr_patches]
                .function = node_misc(node)->block_fn;
            vm->compiler.func_addr_patches[vm->compiler.num_func_addr_patches]
                .tok = node->tok;
            vm->compiler.num_func_addr_patches++;

            // Store invoke pointer at descriptor[0]
            emit_rr(vm, STR_D, r_invoke, r_desc);
            free_temp_reg(r_invoke);

            // Store descriptor size at descriptor[1] so Block_copy knows how
            // much to copy
            int r_size = alloc_temp_reg();
            emit_li3(vm, r_size, descriptor_size);
            int r_size_slot = alloc_temp_reg();
            emit_addi3(vm, r_size_slot, r_desc, 8);
            emit_rr(vm, STR_D, r_size, r_size_slot);
            free_temp_reg(r_size_slot);
            free_temp_reg(r_size);

            // Copy captured variable values into descriptor.
            // A capture may come from the enclosing block's own stack frame
            // (direct local) or from the enclosing block's descriptor
            // (transitive capture from a grandparent scope).  Check the
            // enclosing function's capture list first so we read from the right
            // source.
            //
            // an is_block_var/TY_VLA capture always copies a fixed 8-byte
            // pointer, as before. Any other capture whose type needs more than
            // one word (block_capture_needs_mcpy) has r_val left holding its
            // source *address* instead of its loaded value, and is copied via
            // MCPY -- an exact ty->size copy, not a truncating 8-byte load.
            Obj *enc_fn = vm->compiler.current_fn;
            for (int i = 0; i < num_captures; i++) {
                Obj *cap         = node_misc(node)->block_captures[i];
                int  r_val       = alloc_temp_reg();

                int  enc_cap_idx = (enc_fn && enc_fn->is_block)
                                       ? find_capture_index(enc_fn, cap)
                                       : -1;
                // when the enclosing function is itself genuinely nested
                // (not a block -- a block ancestor's own transitive captures
                // are already covered by enc_cap_idx above), this capture may
                // be owned by one of *its* ancestors rather than living
                // directly in its own frame, reachable only by chasing enc_fn's
                // own
                // __static_link, not a plain bp+offset of enc_fn's frame.
                // Mirrors gen_addr's identical ND_VAR case (codegen_addr.c) via
                // the shared emit_static_chain_var_addr.
                Obj *outer_owner =
                    (enc_cap_idx < 0 && cap->is_local && enc_fn)
                        ? belongs_to_outer_function(vm, enc_fn, cap)
                        : NULL;
                bool wide_copy = !cap->is_block_var &&
                                 cap->ty->kind != TY_VLA &&
                                 block_capture_needs_mcpy(cap->ty);

                if (enc_cap_idx >= 0) {
                    // Variable lives in the enclosing block's descriptor: read
                    // via
                    // __static_link so we don't use a stale stack offset from
                    // an outer function's frame. Compiler-internal chase
                    //: every intermediate address here feeds an
                    // immediate load.
                    Obj *static_link = find_static_link_var(enc_fn);
                    emit_lea3(vm, r_val, static_link->offset);
                    emit_rr(vm, LDR_D, r_val, r_val);     // descriptor ptr
                    emit_addi3(vm, r_val, r_val,
                               cc_block_capture_offset(
                                   enc_fn, enc_cap_idx)); // slot addr
                    if (cap->is_block_var)
                        emit_rr(vm, LDR_D, r_val,
                                r_val);   // heap ptr from descriptor slot
                    else if (!wide_copy)
                        emit_load(vm, cap->ty, r_val,
                                  r_val); // value from descriptor slot
                    // else: r_val already holds the slot's own address, used as
                    // the MCPY source below -- the enclosing descriptor's slot
                    // holds the aggregate's bytes inline, same as any other
                    // capture source.
                } else if (cap->is_block_var) {
                    // __block var: copy heap pointer. Either directly in the
                    // enclosing frame (slot address only feeds the immediate
                    // load) or owned by one of enc_fn's own
                    // ancestors -- reached via the static-link chase instead.
                    if (outer_owner) {
                        emit_static_chain_var_addr(vm, enc_fn, outer_owner, cap,
                                                   r_val);
                    } else {
                        emit_lea3_var(vm, r_val, cap);
                        emit_rr(vm, LDR_D, r_val, r_val);
                    }
                } else if (cap->is_local) {
                    // Regular local: copy value. Either directly in the
                    // enclosing stack (slot address only feeds the immediate
                    // load, unless it's the MCPY source address itself,
                    // wide_copy) or, per, owned by one of enc_fn's own
                    // ancestors -- reached via the static-link chase instead.
                    if (outer_owner) {
                        emit_static_chain_var_addr(vm, enc_fn, outer_owner, cap,
                                                   r_val);
                    } else {
                        emit_lea3_var(vm, r_val, cap);
                        // A by-pointer param's slot holds the value's address.
                        if (cap->is_param && param_slot_holds_pointer(cap->ty))
                            emit_rr(vm, LDR_D, r_val, r_val);
                    }
                    // A slot of this frame is a known bp-relative address, so
                    // only the static-chain case needs a pointer check.
                    if (!wide_copy)
                        emit_load_ex(vm, cap->ty, r_val, r_val,
                                     outer_owner != NULL);
                } else {
                    // Global
                    emit_lda3(vm, r_val, cap->offset);
                    if (!wide_copy)
                        emit_load(vm, cap->ty, r_val, r_val);
                }

                // Store at descriptor[cc_block_capture_offset(node->block_fn,
                // i)]
                int r_cap_addr = alloc_temp_reg();
                emit_addi3(
                    vm, r_cap_addr, r_desc,
                    cc_block_capture_offset(node_misc(node)->block_fn, i));
                if (wide_copy) {
                    mark_temp_reg_used(r_val);
                    mark_temp_reg_used(r_cap_addr);
                    // The destination is this call's own descriptor local, a
                    // known frame address; only the source can be a pointer
                    // chased through __static_link.
                    if (vm->flags & CCCC_BOUNDS_CHECKS)
                        emit_rri(vm, CHKD, r_val, 0, (long long)cap->ty->size);
                    emit_mov3(vm, REG_A0, r_cap_addr);
                    emit_mov3(vm, REG_A1, r_val);
                    emit_li3(vm, REG_A2, (long long)cap->ty->size);
                    emit(vm, MCPY);
                    emit_mem_shadow(vm, CHKT3_MODE_MCPY);
                } else {
                    emit_rr(vm, STR_D, r_val, r_cap_addr);
                }
                free_temp_reg(r_cap_addr);
                free_temp_reg(r_val);
            }

            // Return descriptor address
            if (dest_reg != r_desc) {
                emit_mov3(vm, dest_reg, r_desc);
            }
            free_temp_reg(r_desc);
            return;
        }

        case ND_BLOCK_CALL: {
            // Block invocation via descriptor:
            // 1. Evaluate block expression to get descriptor address
            // 2. Load function pointer from descriptor[0]
            // 3. Pass descriptor in A0 (as __static_link for captured vars)
            // 4. Pass user arguments in A1-A7

            // The call overwrites every temporary, so none holds a live value.
            reset_temp_regs();

            // First, evaluate block expression to get descriptor address. A
            // call in an argument clobbers every register, so the descriptor
            // waits on the stack and comes back before the call.
            bool args_have_call = false;
            for (Node *a = node->args; a; a = a->next)
                args_have_call |= contains_funcall(a);
            int r_desc = alloc_temp_reg();
            gen_expr(vm, node->lhs, r_desc);
            if (args_have_call) {
                emit_psh3(vm, r_desc);
                free_temp_reg(r_desc);
            } else {
                mark_temp_reg_used(r_desc);
            }

            // Count arguments
            // int nargs = 0;
            // for (Node *a = node->args; a; a = a->next) nargs++;

            // Generate user arguments into A1-A7 for ints, FREG_A0-A7 for
            // floats. The descriptor occupies REG_A0 (int slot 0), so int args
            // start at int_arg_idx=1; there is no float static-link, so float
            // args start at float_arg_idx=0. This must match the independent
            // int/float register counters ENT3 uses to spill incoming params
            // (op_ENT3_fn, src/ops.c) -- a single combined "user args start at
            // A1" counter applied to both register files (the previous scheme
            // here) puts float args in the wrong FREG_A* slot as soon as a
            // block takes both an int and a float parameter, or a float
            // parameter at all, since ENT3 counts int and float params
            // separately. Pre-existing bug, found and fixed alongside.
            int int_arg_idx   = 1;
            int float_arg_idx = 0;
            // A prototyped variadic block takes its tail in integer registers;
            // an unprototyped one keeps the fixed-param convention.
            Type *blk_ty = node->lhs->ty;
            int   nfixed = 0;
            for (Type *p = blk_ty->params; p; p = p->next)
                nfixed++;
            bool blk_variadic = blk_ty->is_variadic && !blk_ty->is_unprototyped;
            int  arg_i        = 0;
            for (Node *a = node->args; a; a = a->next, arg_i++) {
                add_type(vm, a);
                // An argument holding a call clobbers the registers already
                // placed (A0 is still free, so A1.. and the float args), so
                // they wait on the stack while it runs.
                int saved_int   = 0;
                int saved_float = 0;
                if (contains_funcall(a)) {
                    saved_int = int_arg_idx - 1;
                    for (int j = int_arg_idx - 1; j >= 1; j--)
                        emit_psh3(vm, REG_A0 + j);
                    saved_float = float_arg_idx;
                    for (int j = float_arg_idx - 1; j >= 0; j--) {
                        emit_rr(vm, FR2R, REG_T0, FREG_A0 + j);
                        emit_psh3(vm, REG_T0);
                    }
                }
                if (is_flonum(a->ty) && blk_variadic && arg_i >= nfixed) {
                    if (int_arg_idx >= 8) {
                        error_tok(vm, a->tok, "too many block arguments");
                    }
                    int fs = gen_flonum_arg_to_scratch(vm, a);
                    emit_rr(vm, FR2R, REG_A0 + int_arg_idx, fs);
                    free_temp_reg(fs);
                    int_arg_idx++;
                } else if (is_flonum(a->ty)) {
                    if (float_arg_idx >= 8) {
                        error_tok(vm, a->tok, "too many block arguments");
                    }
                    // Evaluate into a temp-numbered float scratch, not
                    // FREG_A0+float_arg_idx directly -- see
                    // gen_flonum_arg_to_scratch: a leading integer arg
                    // already placed in REG_A1+k could otherwise be clobbered
                    // by an integer scratch this expression's own codegen
                    // reuses (e.g. deref address, int->float cast source).
                    int fs = gen_flonum_arg_to_scratch(vm, a);
                    emit_fmov3(vm, FREG_A0 + float_arg_idx, fs);
                    free_temp_reg(fs);
                    float_arg_idx++;
                } else if (is_complex(a->ty)) {
                    if (int_arg_idx >= 8) {
                        error_tok(vm, a->tok, "too many block arguments");
                    }
                    gen_complex_arg_ptr(vm, a, REG_A0 + int_arg_idx);
                    int_arg_idx++;
                } else {
                    if (int_arg_idx >= 8) {
                        error_tok(vm, a->tok, "too many block arguments");
                    }
                    gen_expr(vm, a, REG_A0 + int_arg_idx);
                    int_arg_idx++;
                }
                for (int j = 0; j < saved_float; j++) {
                    emit_pop3(vm, REG_T0);
                    emit_rr(vm, R2FR, FREG_A0 + j, REG_T0);
                }
                for (int j = 1; j <= saved_int; j++)
                    emit_pop3(vm, REG_A0 + j);
            }

            if (args_have_call) {
                r_desc = alloc_temp_reg();
                emit_pop3(vm, r_desc);
            }

            // Load function pointer from descriptor[0]
            int r_fn = alloc_temp_reg();
            emit_rr(vm, LDR_D, r_fn, r_desc);

            // Pass descriptor in A0 (for __static_link access to captures)
            emit_mov3(vm, REG_A0, r_desc);
            free_temp_reg(r_desc);

            // Indirect call via function pointer
            emit(vm, CALLI);
            emit_word(vm, ENCODE_R(r_fn));
            free_temp_reg(r_fn);

            reset_temp_regs();

            // Result is in REG_A0 or FREG_A0
            if (is_flonum(node->ty)) {
                if (dest_reg != FREG_A0) {
                    emit_fmov3(vm, dest_reg, FREG_A0);
                }
            } else if (dest_reg != REG_A0) {
                emit_mov3(vm, dest_reg, REG_A0);
            }
            return;
        }

        default:
            error_tok(vm, node->tok,
                      "codegen: unsupported expression node kind %d",
                      node->kind);
    }
}

// An aggregate's value is its address, which its user copies from or, for a
// wide _BitInt, passes to a helper the race checker does not see into.
static void emit_aggregate_race_check(VirtualMachine *vm, Node *node,
                                      int r_addr) {
    Type *ty = node->ty;
    if (!ty || r_addr == REG_ZERO ||
        (node->kind != ND_VAR && node->kind != ND_DEREF &&
         node->kind != ND_MEMBER))
        return;
    if (node->kind == ND_MEMBER && node->member->is_bitfield)
        return;
    bool wide = is_wide_bitint(ty);
    if (!wide && ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        return;
    if (ty->is_atomic)
        emit_race_atomic(vm, ty, r_addr, RACE_LOAD, 0);
    else if (wide)
        emit_rri(vm, RACECHK, r_addr, RACE_READ, RACECHK_IMM(0, ty->size, 0));
}

void gen_expr(VirtualMachine *vm, Node *node, int dest_reg) {
    if (node)
        cc_stack_check(vm, node->tok);
    if (node && dest_reg != REG_ZERO)
        mark_frame_value(vm, node);
    gen_expr_value(vm, node, dest_reg);
    if (vm->flags & CCCC_THREAD_SAFETY)
        emit_aggregate_race_check(vm, node, dest_reg);
}
