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
// Lane-wise operations on vector_size types (ND_VECTOR_OP). They are typed here
// and printed by serialize_expr.c; the VM does not run them.

#include "./parse_internal.h"

static bool is_vector(Type *ty) {
    return ty && ty->is_vector;
}

bool is_vector_compare(int op) {
    return op == ND_EQ || op == ND_NE || op == ND_LT || op == ND_LE;
}

const char *vector_op_symbol(int op) {
    switch (op) {
        case ND_ADD:    return "+";
        case ND_SUB:    return "-";
        case ND_MUL:    return "*";
        case ND_DIV:    return "/";
        case ND_MOD:    return "%";
        case ND_BITAND: return "&";
        case ND_BITOR:  return "|";
        case ND_BITXOR: return "^";
        case ND_SHL:    return "<<";
        case ND_SHR:    return ">>";
        case ND_EQ:     return "==";
        case ND_NE:     return "!=";
        case ND_LT:     return "<";
        case ND_LE:     return "<=";
        case ND_NEG:    return "-";
        case ND_BITNOT: return "~";
        default:        return NULL;
    }
}

static Node *vector_node(VirtualMachine *vm, int op, Node *lhs, Node *rhs,
                         Type *ty, Token *tok) {
    Node *node = new_binary(vm, ND_VECTOR_OP, lhs, rhs, tok);
    node->val  = op;
    node->ty   = unqualified(vm, ty);
    return node;
}

// Whether every value of the scalar `n`, or its constant value, is a value of
// `elem`. An integer of the element's size counts whatever its sign.
static bool scalar_fits(VirtualMachine *vm, Node *n, Type *elem) {
    Type *ty       = n->ty;
    bool  constant = is_const_expr(vm, n);
    if (!is_integer(ty)) {
        if (is_integer(elem))
            return false;
        if (!constant || is_float16(ty))
            return ty->size <= elem->size;
        double v = eval_double(vm, n);
        if (v != v)
            return true;
        if (elem->kind == TY_FLOAT)
            return (double)(float)v == v;
        if (is_float16(elem)) {
            double unit = __builtin_fabs(v) < 0x1p-14
                              ? 0x1p-24
                              : __builtin_ldexp(1, __builtin_ilogb(v) - 10);
            return !v || __builtin_isinf(v) ||
                   (__builtin_fabs(v) < 65536 &&
                    v / unit == __builtin_trunc(v / unit));
        }
        return true;
    }

    int digits = is_integer(elem)          ? 0
                 : is_float16(elem)        ? 11
                 : elem->kind == TY_FLOAT  ? 24
                 : elem->kind == TY_DOUBLE ? 53
                                           : 64;
    if (!constant || ty->size > 8)
        return digits ? ty->size * 8 - !ty->is_unsigned <= digits
                      : ty->size <= elem->size;
    long long v = eval(vm, n);
    if (digits) {
        unsigned long long m = v < 0 && !ty->is_unsigned
                                   ? -(unsigned long long)v
                                   : (unsigned long long)v;
        if (digits == 11 && m > 65504)
            return false;
        while (m && !(m & 1))
            m >>= 1;
        return digits >= 64 || m < 1ULL << digits;
    }
    if (elem->size >= 8)
        return true;
    if (ty->is_unsigned && v < 0)
        return false;
    int bits = elem->size * 8;
    return v >= -(1LL << (bits - 1)) &&
           v < 1LL << (elem->is_unsigned ? bits : bits - 1);
}

// Elements that differ at most in sign.
static bool same_elements(Type *a, Type *b) {
    return a->array_len == b->array_len && a->base->kind == b->base->kind &&
           a->base->is_long_long == b->base->is_long_long;
}

static bool is_scalar_number(Type *ty) {
    return is_integer(ty) || is_flonum(ty) || is_float16(ty);
}

static bool same_lanes(Type *a, Type *b) {
    return a->array_len == b->array_len && a->base->size == b->base->size;
}

static bool is_mask(Node *n) {
    if (n->kind != ND_VECTOR_OP || !n->ty)
        return false;
    if (is_vector_compare((int)n->val))
        return true;
    switch (n->val) {
        case ND_BITNOT:
            return is_mask(n->lhs);
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
            return is_mask(n->lhs) && is_mask(n->rhs);
        default:
            return false;
    }
}

static void set_mask_type(Node *n, Type *ty) {
    n->ty = ty;
    if (is_vector_compare((int)n->val))
        return;
    set_mask_type(n->lhs, ty);
    if (n->rhs)
        set_mask_type(n->rhs, ty);
}

// The lanes of a comparison are all ones or all zeros, so its result becomes
// whichever integer vector of that shape it meets.
bool adopt_mask_type(VirtualMachine *vm, Node *value, Type *to) {
    if (!is_vector(to) || !is_mask(value) || !is_integer(to->base) ||
        !same_lanes(value->ty, to))
        return false;
    set_mask_type(value, unqualified(vm, to));
    return true;
}

static Node *cast_scalar(VirtualMachine *vm, Node *n, Type *vec, Token *tok) {
    if (!scalar_fits(vm, n, vec->base))
        error_tok(vm, tok,
                  "a value of type '%s' may not fit the elements of '%s'; cast "
                  "it to the element type",
                  cc_type_spelling(vm, n->ty), cc_type_spelling(vm, vec));
    return new_cast(vm, n, unqualified(vm, vec->base));
}

static Type *unsigned_vector(VirtualMachine *vm, Type *vec) {
    Type *elem        = copy_type(vm, unqualified(vm, vec->base));
    elem->is_unsigned = true;
    elem->origin      = NULL;
    // `signed char` and `char` share one unsigned type.
    elem->is_signed_char = false;
    return vector_of(vm, elem, vec->array_len);
}

static Type *mask_type(VirtualMachine *vm, Type *vec, Token *tok) {
    int   size = vec->base->size;
    Type *elem = size == 1   ? ty_schar
                 : size == 2 ? ty_short
                 : size == 4 ? ty_int
                 : size == 8 ? ty_long
                             : bitint_type(vm, tok, 128, false);
    return vector_of(vm, elem, vec->array_len);
}

static noreturn void invalid_operands(VirtualMachine *vm, const char *sym,
                                      Type *l, Type *r, Token *tok) {
    bool reinterpret = is_vector(l) && is_vector(r) && l->size == r->size &&
                       !is_compatible(l, r);
    error_tok(vm, tok, "invalid operands to %s ('%s' and '%s')%s", sym,
              cc_type_spelling(vm, l), cc_type_spelling(vm, r),
              reinterpret ? "; cast one to the other's type" : "");
}

Node *vector_binary(VirtualMachine *vm, int op, const char *sym, Node *lhs,
                    Node *rhs, Token *tok) {
    add_type(vm, lhs);
    add_type(vm, rhs);
    Type *l = lhs->ty, *r = rhs->ty;
    if ((!is_vector(l) && !is_vector(r)) || is_error_type(l) ||
        is_error_type(r))
        return NULL;
    if (is_dependent(l) || is_dependent(r))
        return vector_node(vm, op, lhs, rhs, ty_comptime, tok);

    Type *vec   = is_vector(l) ? l : r;
    bool  shift = op == ND_SHL || op == ND_SHR;
    bool  whole = shift || op == ND_MOD || op == ND_BITAND ||
                 op == ND_BITOR || op == ND_BITXOR;
    if (whole && !is_integer(vec->base))
        invalid_operands(vm, sym, l, r, tok);

    if (is_vector(l) && is_vector(r)) {
        if (!shift && is_mask(lhs) != is_mask(rhs) &&
            (adopt_mask_type(vm, lhs, r) || adopt_mask_type(vm, rhs, l))) {
            l = lhs->ty;
            r = rhs->ty;
        }
        if (shift ? !is_integer(r->base) || !same_lanes(l, r)
                  : !same_elements(l, r) && !adopt_mask_type(vm, rhs, l) &&
                        !adopt_mask_type(vm, lhs, r))
            invalid_operands(vm, sym, l, r, tok);
        vec = lhs->ty;
    } else {
        Node **scalar = is_vector(l) ? &rhs : &lhs;
        if (!is_scalar_number((*scalar)->ty))
            invalid_operands(vm, sym, l, r, tok);
        if (shift && scalar == &rhs) {
            if (!is_integer(r))
                invalid_operands(vm, sym, l, r, tok);
            rhs = new_cast(vm, rhs, unqualified(vm, vec->base));
        } else {
            *scalar = cast_scalar(vm, *scalar, vec, tok);
        }
    }
    if (!is_vector_compare(op))
        return vector_node(vm, op, lhs, rhs, vec, tok);

    // clang compares lanes of mixed sign as the left operand's type and gcc as
    // unsigned.
    Type *lt = lhs->ty, *rt = rhs->ty;
    if ((op == ND_LT || op == ND_LE) && is_vector(lt) && is_vector(rt) &&
        is_integer(vec->base) && lt->base->is_unsigned != rt->base->is_unsigned) {
        warn_tok(vm, tok, CCCC_WARN_SIGN_COMPARE,
                 "comparison of vectors with different signs");
        Type *common = unsigned_vector(vm, vec);
        lhs          = vector_node(vm, ND_CAST, lhs, NULL, common, tok);
        rhs          = vector_node(vm, ND_CAST, rhs, NULL, common, tok);
    }
    return vector_node(vm, op, lhs, rhs, mask_type(vm, vec, tok), tok);
}

Node *vector_unary(VirtualMachine *vm, int op, const char *sym, Node *operand,
                   Token *tok) {
    add_type(vm, operand);
    if (!is_vector(operand->ty))
        return NULL;
    if (op == ND_BITNOT && !is_integer(operand->ty->base))
        error_tok(vm, tok, "invalid operand to unary %s ('%s')", sym,
                  cc_type_spelling(vm, operand->ty));
    return vector_node(vm, op, operand, NULL, operand->ty, tok);
}

// The lane-wise form of an operation built outside the parser, or NULL.
Node *vector_operation(VirtualMachine *vm, int op, Node *lhs, Node *rhs,
                       Token *tok) {
    const char *sym = vector_op_symbol(op);
    if (!sym || !lhs)
        return NULL;
    if (op == ND_NEG || op == ND_BITNOT)
        return vector_unary(vm, op, sym, lhs, tok);
    return rhs ? vector_binary(vm, op, sym, lhs, rhs, tok) : NULL;
}

// A cast keeps the bits: to another vector, or between a vector and an integer
// of its size.
Node *vector_cast(VirtualMachine *vm, Node *expr, Type *to, Token *tok) {
    add_type(vm, expr);
    Type *from = expr->ty;
    if ((!is_vector(from) && !is_vector(to)) || is_dependent(from) ||
        is_error_type(from) || to->kind == TY_VOID)
        return NULL;
    if (from->size != to->size || !(is_vector(from) || is_integer(from)) ||
        !(is_vector(to) || is_integer(to))) {
        bool splat = is_vector(to) && is_scalar_number(from);
        error_tok(vm, tok, "invalid cast to type '%s' from type '%s'%s",
                  cc_type_spelling(vm, to), cc_type_spelling(vm, from),
                  splat ? "; to set every element, add it to a zero vector"
                        : "");
    }
    return vector_node(vm, ND_CAST, expr, NULL, to, tok);
}

static void require_vector(VirtualMachine *vm, Node *n, const char *name) {
    cc_reject_dependent(vm, n);
    add_type(vm, n);
    if (!is_vector(n->ty))
        error_tok(vm, n->tok, "'%s' needs a vector, not a value of type '%s'",
                  name, cc_type_spelling(vm, n->ty));
}

// __builtin_shufflevector(a, b, indices...)
Node *vector_shuffle(VirtualMachine *vm, Node *a, Node *b, Node *indices,
                     Token *tok) {
    require_vector(vm, a, "__builtin_shufflevector");
    require_vector(vm, b, "__builtin_shufflevector");
    if (!is_compatible(unqualified(vm, a->ty), unqualified(vm, b->ty)) &&
        !adopt_mask_type(vm, b, a->ty) && !adopt_mask_type(vm, a, b->ty))
        error_tok(vm, tok,
                  "'__builtin_shufflevector' needs two vectors of one type, not "
                  "'%s' and '%s'",
                  cc_type_spelling(vm, a->ty), cc_type_spelling(vm, b->ty));
    int  total = a->ty->array_len * 2, count = 0;
    Node head = {}, *cur = &head;
    for (Node *n = indices, *next; n; n = next, count++) {
        next = n->next;
        cc_reject_dependent(vm, n);
        add_type(vm, n);
        if (!is_integer(n->ty) || !is_const_expr(vm, n))
            error_tok(vm, n->tok,
                      "'__builtin_shufflevector' needs constant integer indices");
        long long index = eval(vm, n);
        if (index < -1 || index >= total)
            error_tok(vm, n->tok, "index %lld is outside -1 to %d", index,
                      total - 1);
        cur = cur->next = new_num(vm, index, n->tok);
        add_type(vm, cur);
    }
    if (!count || count & (count - 1))
        error_tok(vm, tok,
                  "'__builtin_shufflevector' needs a power of two of indices, "
                  "not %d",
                  count);
    Node *node = vector_node(vm, VECTOR_SHUFFLE, a, b,
                             vector_of(vm, unqualified(vm, a->ty->base), count),
                             tok);
    node->args = head.next;
    return node;
}

// __builtin_convertvector(vec, type)
Node *vector_convert(VirtualMachine *vm, Node *vec, Type *to, Token *tok) {
    require_vector(vm, vec, "__builtin_convertvector");
    if (!is_vector(to) || to->array_len != vec->ty->array_len)
        error_tok(vm, tok,
                  "'__builtin_convertvector' needs a vector type of %d elements, "
                  "not '%s'",
                  vec->ty->array_len, cc_type_spelling(vm, to));
    return vector_node(vm, VECTOR_CONVERT, vec, NULL, to, tok);
}

// The elements of a const vector are const.
void vector_element_type(VirtualMachine *vm, Node *vec, Node *elem) {
    if (!is_vector(vec->ty) || (!vec->ty->is_const && !vec->ty->is_volatile))
        return;
    add_type(vm, elem);
    elem->ty = copy_type(vm, elem->ty);
    elem->ty->is_const |= vec->ty->is_const;
    elem->ty->is_volatile |= vec->ty->is_volatile;
}

// The operand of a subscript: a vector that is not an lvalue is held in a
// temporary, and `*rvalue` is set because its elements cannot be assigned.
Node *vector_subscript(VirtualMachine *vm, Node *vec, bool *rvalue,
                       Token *tok) {
    add_type(vm, vec);
    if (is_vector(vec->ty) && vec->ty->is_atomic)
        error_tok(vm, tok,
                  "an element of an _Atomic vector cannot be accessed; copy the "
                  "vector first");
    *rvalue = is_vector(vec->ty) && !node_is_lvalue(vec, LV_TEMP_COMMA);
    if (!*rvalue)
        return vec;
    return new_cast(vm, addr_of_operand(vm, vec, tok),
                    pointer_to(vm, vec->ty->base));
}
