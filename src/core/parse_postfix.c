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

// Postfix, unary, and primary expressions: struct/array/function-call
// postfix operators, _Generic, format-string validation, and primary() itself.

#include "./parse_internal.h"
#include "vm_runtime.h"
#include "host.h"
#include <float.h>

static Node *postfix(VirtualMachine *vm, Token **rest, Token *tok);

static bool is_bitfield_member(const Node *n) {
    return n->kind == ND_MEMBER && !is_error_type(n->ty) && n->member &&
           n->member->is_bitfield;
}

static void check_unary_operand(VirtualMachine *vm, const char *sym,
                                Node *operand, bool integer_only, Token *tok) {
    add_type(vm, operand);
    if (!arith_operand_ok(operand->ty, integer_only))
        error_tok(vm, tok, "invalid operand to unary %s", sym);
}

Node *cc_unary_plus(VirtualMachine *vm, Node *operand, Token *tok) {
    Node *made = cc_overloaded_unary(vm, "+", operand, tok);
    if (made)
        return made;
    add_type(vm, operand);
    if (operand->ty->is_vector)
        return vector_cast(vm, operand, operand->ty, tok);
    check_unary_operand(vm, "+", operand, false, tok);
    if (is_dependent(operand->ty))
        return new_cast(vm, operand, ty_comptime);
    Node *promoted = promote_operand(vm, operand);
    // The result is a value, never an lvalue, even when no promotion applies.
    if (promoted != operand || is_error_type(promoted->ty))
        return promoted;
    return new_cast(vm, promoted, unqualified(vm, promoted->ty));
}

Node *cc_unary_not(VirtualMachine *vm, Node *operand, Token *tok) {
    Node *made = cc_overloaded_unary(vm, "!", operand, tok);
    if (made)
        return made;
    Node *node = new_unary(vm, ND_NOT, operand, tok);
    if (cc_overload_pending(vm, operand, NULL))
        node->ty = ty_comptime;
    return node;
}

Node *cc_unary_negate(VirtualMachine *vm, Node *operand, Token *tok) {
    Node *made = cc_overloaded_unary(vm, "-", operand, tok);
    if (made)
        return made;
    Node *lanes = vector_unary(vm, ND_NEG, "-", operand, tok);
    if (lanes)
        return lanes;
    check_unary_operand(vm, "-", operand, false, tok);
    return new_unary(vm, ND_NEG, operand, tok);
}

// Dereferencing a function gives the function (C11 6.5.3.2p4).
Node *cc_unary_deref(VirtualMachine *vm, Node *operand, Token *tok) {
    add_type(vm, operand);
    reject_vector(vm, operand, tok);
    if (operand->ty->kind == TY_FUNC)
        return operand;
    return new_unary(vm, ND_DEREF, operand, tok);
}

Node *cc_unary_bitnot(VirtualMachine *vm, Node *operand, Token *tok) {
    Node *made = cc_overloaded_unary(vm, "~", operand, tok);
    if (made)
        return made;
    add_type(vm, operand);
    if (is_complex(operand->ty)) {
        Node *conj = new_unary(vm, ND_COMPLEX, operand, tok);
        conj->val  = 3;
        conj->ty   = unqualified(vm, operand->ty);
        return conj;
    }
    Node *lanes = vector_unary(vm, ND_BITNOT, "~", operand, tok);
    if (lanes)
        return lanes;
    check_unary_operand(vm, "~", operand, true, tok);
    return new_unary(vm, ND_BITNOT, operand, tok);
}

Node *cc_reflect_name(VirtualMachine *vm, Token *name) {
    if (name->kind != TK_IDENT)
        error_tok(vm, name, "__cccc_reflect expects a name");

    // Look up the handle typedefs from reflection.h; fall back to void *.
    Token type_name = {.kind = TK_IDENT, .loc = "Type", .len = 4};
    Token obj_name  = {.kind = TK_IDENT, .loc = "Obj", .len = 3};

    Type *found_ty  = find_typedef(vm, name);
    if (!found_ty)
        found_ty = find_tag(vm, name);
    if (found_ty) {
        cc_note_comptime_handle(vm, found_ty, CC_H_TYPE);
        Node *node = new_ulong(vm, (uint64_t)(uintptr_t)found_ty, name);
        Type *meta = find_typedef(vm, &type_name);
        node->ty   = meta ? pointer_to(vm, meta) : pointer_to(vm, ty_void);
        return node;
    }

    VarScope *vs = find_var(vm, name);
    if (vs && vs->var) {
        cc_note_comptime_handle(vm, vs->var, CC_H_OBJ);
        Node *node = new_ulong(vm, (uint64_t)(uintptr_t)vs->var, name);
        Type *meta = find_typedef(vm, &obj_name);
        node->ty   = meta ? pointer_to(vm, meta) : pointer_to(vm, ty_void);
        return node;
    }

    error_tok(vm, name, "__cccc_reflect(%.*s): unknown name", name->len,
              name->loc);
}

// __cccc_reflect(name): a typedef or tag becomes a `Type *`, a variable or
// function an `Obj *`, both resolved at parse time to a pointer constant.
static Node *reflect_call(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *name = skip(vm, tok->next, "(");
    Node  *node = cc_reflect_name(vm, name);
    *rest       = skip(vm, name->next, ")");
    return node;
}

// A struct or union load as a value of its own: codegen gives an aggregate's
// address, which would read the object again.
static Node *atomic_result(VirtualMachine *vm, Node *load) {
    add_type(vm, load);
    if (!is_struct_or_union(load->ty))
        return load;
    if (!vm->compiler.current_fn)
        error_tok(vm, load->tok, "atomic operation outside a function");
    Obj  *copy = new_lvar(vm, "", 0, unqualified(vm, load->ty));
    Node *set  = new_binary(vm, ND_ASSIGN, new_var_node(vm, copy, load->tok),
                            load, load->tok);
    return new_binary(vm, ND_COMMA, set, new_var_node(vm, copy, load->tok),
                      load->tok);
}

static Node *static_objsize(VirtualMachine *vm, Node *ptr, long long type_arg,
                            Token *start) {
    add_type(vm, ptr);

    // Conservative default: type 0/1 → (size_t)-1, type 2/3 → 0.
    size_t result = (type_arg & 2) ? 0 : (size_t)-1;

    // Helper: bytes remaining in `info` for this type_arg.
#define OBJSZ_REMAINING(info)                                                  \
    ({                                                                         \
        int _rem = (type_arg & 1) ? (info).sub_size - (info).sub_offset        \
                                  : (info).base_size - (info).base_offset;     \
        _rem > 0 ? (size_t)_rem : (size_t)0;                                   \
    })

    if (ptr->kind == ND_COND) {
        // Ternary: resolve each branch; combine with max (type 0/1) or
        // min (type 2/3).  If either branch is unresolvable, keep the
        // conservative default.
        ObjSizeInfo ti, ei;
        if (objsize_resolve_ptr(vm, node_ctl(ptr)->then, &ti) &&
            objsize_resolve_ptr(vm, node_ctl(ptr)->els, &ei)) {
            size_t sa = OBJSZ_REMAINING(ti);
            size_t sb = OBJSZ_REMAINING(ei);
            result = (type_arg & 2) ? (sa < sb ? sa : sb) : (sa > sb ? sa : sb);
        }
    } else {
        ObjSizeInfo info;
        Member     *m;
        Node       *sub_base, *sub_off;
        if (objsize_resolve_ptr(vm, ptr, &info)) {
            result = OBJSZ_REMAINING(info);
        } else if ((type_arg & 1) &&
                   objsize_resolve_subobject(vm, ptr, &m, &sub_base,
                                             &sub_off) &&
                   is_const_expr(vm, sub_off)) {
            // The member bounds the answer even when its object doesn't.
            int64_t off = eval(vm, sub_off);
            if (off >= 0 && off <= m->ty->size)
                result = (size_t)(m->ty->size - off);
        }
    }

#undef OBJSZ_REMAINING

    Node *node = new_node(vm, ND_NUM, start);
    node->val  = (int64_t)result;
    node->ty   = ty_ulong;

    // constant malloc-family allocation tracking. A bare pointer
    // variable (through casts) whose declaration initializer was
    // recognized as `malloc(const)`/`calloc(const,const)`/etc. gets its
    // size resolved *after* the whole function is parsed, not here — a
    // later reassignment or address-of (including across a loop
    // back-edge) must be able to poison it first. See
    // resolve_objsize_queries. The node already holds the conservative
    // fallback, so if it's never upgraded (or this turns out not to be a
    // whole-function query, e.g. objsize_resolve_ptr already resolved a
    // more specific path above) behavior is unchanged.
    //
    // The query is only registered when it is asked from the *same*
    // function the pointer was declared in. A query made from inside a
    // nested function / block on an enclosing-scope pointer would
    // otherwise be resolved (and its ND_NUM frozen) the instant that
    // inner function finishes parsing — which happens *before* a later
    // reassignment in the enclosing scope is even parsed, let alone
    // poison-scanned. Restricting registration this way means such
    // cross-scope queries always keep the conservative fallback, which
    // is exactly what a same-function query would fall back to anyway
    // once reassigned.
    if (ptr->kind != ND_COND) {
        // peel casts *and* constant-offset ND_ADDs (interior
        // pointers, e.g. `p + 32`, written inline in the builtin's
        // argument) down to the base tracked var, accumulating the byte
        // delta. `base` may itself be a derived var (`q = p +
        // const`), in which case objsize_effective_remaining follows the
        // chain at resolve time. A non-constant offset (or an
        // unresolvable/untracked base) simply skips registration,
        // leaving the conservative fallback already stored in `node`.
        // This is deliberately *not* done in objsize_resolve_ptr, which
        // runs at parse time before objsize_unsafe can be poisoned by a
        // later reassignment -- see resolve_objsize_queries.
        Obj *base;
        int  base_offset;
        if (objsize_peel_offset_chain(vm, ptr, &base, &base_offset, type_arg) &&
            base->objsize_has_alloc &&
            obj_size(base)->objsize_decl_fn == vm->compiler.current_fn) {
            struct ObjSizeQuery *q = arena_alloc(&vm->compiler.parser_arena,
                                                 sizeof(struct ObjSizeQuery));
            q->node                = node;
            q->var                 = base;
            q->offset              = base_offset;
            q->next                = vm->compiler.objsize_queries;
            vm->compiler.objsize_queries = q;
        }
    }

    return node;
}

static Node *dynamic_objsize(VirtualMachine *vm, Node *ptr, long long type_arg,
                             Token *start) {
    add_type(vm, ptr);

    // Static fold: try to resolve at compile time (same as
    // __builtin_object_size). Ternary (ND_COND) is handled by resolving
    // both branches and combining.
#define DYNOSZ_REMAINING(info)                                                 \
    ({                                                                         \
        int _rem = (type_arg & 1) ? (info).sub_size - (info).sub_offset        \
                                  : (info).base_size - (info).base_offset;     \
        _rem > 0 ? (size_t)_rem : (size_t)0;                                   \
    })

    {
        bool   folded      = false;
        size_t fold_result = 0;
        if (ptr->kind == ND_COND) {
            ObjSizeInfo ti, ei;
            if (objsize_resolve_ptr(vm, node_ctl(ptr)->then, &ti) &&
                objsize_resolve_ptr(vm, node_ctl(ptr)->els, &ei)) {
                size_t sa = DYNOSZ_REMAINING(ti);
                size_t sb = DYNOSZ_REMAINING(ei);
                fold_result =
                    (type_arg & 2) ? (sa < sb ? sa : sb) : (sa > sb ? sa : sb);
                folded = true;
            }
        } else {
            ObjSizeInfo info;
            if (objsize_resolve_ptr(vm, ptr, &info)) {
                fold_result = DYNOSZ_REMAINING(info);
                folded      = true;
            }
        }
        if (folded) {
            Node *node = new_node(vm, ND_NUM, start);
            node->val  = (int64_t)fold_result;
            node->ty   = ty_ulong;
#undef DYNOSZ_REMAINING
            return node;
        }
    }
#undef DYNOSZ_REMAINING

    // Runtime path: emit DYNOBJSZ opcode that reads the heap block's size at runtime.
    Node *node = new_node(vm, ND_DYNOBJ_SIZE, start);
    node->lhs  = ptr;
    node->val  = type_arg;
    node->ty   = ty_ulong;
    // Codegen evaluates `ptr` as cond + rhs, keeping the offset into the
    // member.
    Member *m;
    Node   *sub_base, *sub_off;
    if ((type_arg & 1) &&
        objsize_resolve_subobject(vm, ptr, &m, &sub_base, &sub_off)) {
        node->member                 = m;
        node_ctl_mut(vm, node)->cond = sub_base;
        node->rhs                    = sub_off;
    }
    return node;
}

// __builtin_object_size(ptr, type), or __builtin_dynamic_object_size when
// `dynamic`.
Node *cc_objsize_query(VirtualMachine *vm, Node *ptr, int64_t type,
                       bool dynamic, Token *start) {
    add_type(vm, ptr);
    return dynamic ? dynamic_objsize(vm, ptr, type, start)
                   : static_objsize(vm, ptr, type, start);
}

static bool starts_block_literal(VirtualMachine *vm, Token *tok) {
    return equal(tok, "^") && tok->next &&
           (equal(tok->next, "{") || equal(tok->next, "(") ||
            is_typename(vm, tok->next));
}

// unary = ("+" | "-" | "*" | "&" | "!" | "~") cast
//       | ("++" | "--") unary
//       | "&&" ident
//       | "__cccc_reflect" "(" ident ")"
//       | "^" "^" ident
//       | user-prefix-operator cast
//       | "^" block-literal  (Apple blocks extension)
//       | postfix
Node *unary(VirtualMachine *vm, Token **rest, Token *tok) {
    cc_stack_check(vm, tok);
    if (equal(tok, "__cccc_reflect"))
        return reflect_call(vm, rest, tok);
    Token             *after;
    const OperatorDef *op = cc_operator_at(vm, tok, OP_PREFIX, &after);
    if (op) {
        if (tok->kind == TK_IDENT && is_typename(vm, after) &&
            !(after->kind == TK_IDENT &&
              (equal(after->next, ".") || equal(after->next, "("))))
            error_tok(vm, after, "'%s' takes a value, not a type; a struct is "
                                 "made with 'T(...)'",
                      op->spelling);
        return cc_operator_use(vm, op, cast(vm, rest, after), NULL, tok);
    }

    // `^^Name`. No expression of C starts with `^^`.
    if (equal(tok, "^") && equal(tok->next, "^") && !tok->next->has_space) {
        *rest = tok->next->next->next;
        return cc_reflect_name(vm, tok->next->next);
    }

    // Apple blocks: ^{ ... } or ^(params){ ... } or ^returntype(params){ ... }
    if (starts_block_literal(vm, tok))
        return postfix(vm, rest, tok);

    if (equal(tok, "+"))
        return cc_unary_plus(vm, cast(vm, rest, tok->next), tok);

    if (equal(tok, "-"))
        return cc_unary_negate(vm, cast(vm, rest, tok->next), tok);

    if (equal(tok, "&")) {
        Node *lhs = cast(vm, rest, tok->next);
        add_type(vm, lhs);
        reject_rvalue(vm, lhs, "cannot take the address of an rvalue");
        if (is_bitfield_member(lhs)) {
            if (vm->collect_errors &&
                error_tok_recover(vm, tok, "cannot take address of bitfield")) {
                // Return the member itself as an error placeholder
                return lhs;
            }
            error_tok(vm, tok, "cannot take address of bitfield");
        }
        return new_unary(vm, ND_ADDR, lhs, tok);
    }

    if (equal(tok, "*"))
        return cc_unary_deref(vm, cast(vm, rest, tok->next), tok);

    if (equal(tok, "!")) {
        Node *operand = cast(vm, rest, tok->next);
        return cc_unary_not(vm, operand, tok);
    }

    if (equal(tok, "~"))
        return cc_unary_bitnot(vm, cast(vm, rest, tok->next), tok);

    // Read ++i as i+=1, --i as i-=1
    if (equal(tok, "++") || equal(tok, "--")) {
        int   addend = equal(tok, "++") ? 1 : -1;
        Node *lhs    = unary(vm, rest, tok->next);
        check_assignable(vm, lhs);
        Node *one = new_num(vm, 1, tok);
        return to_assign(vm, addend == 1 ? new_add(vm, lhs, one, tok)
                                         : new_sub(vm, lhs, one, tok));
    }

    // [GNU] labels-as-values
    if (equal(tok, "&&")) {
        Node *node         = new_node(vm, ND_LABEL_VAL, tok);
        node_ctl_mut(vm, node)->label     = get_ident(vm, tok->next);
        node_ctl_mut(vm, node)->goto_next = vm->compiler.gotos;
        vm->compiler.gotos = node;
        *rest              = tok->next->next;
        return node;
    }

    return postfix(vm, rest, tok);
}

typedef enum {
    FPC_ISNAN,
    FPC_ISINF,
    FPC_SIGNBIT,
    FPC_CLASSIFY,
    FPC_ISSIGNALING,
    FPC_ISEQSIG,
    FPC_ISEQSIG_ANY // <math.h>'s iseqsig, which also takes two integers
} FpClass;
typedef enum { FPW_FLOAT, FPW_DOUBLE, FPW_LDOUBLE } FpWidth;

// include/math.h's FP_* values, in __builtin_fpclassify's argument order.
enum {
    CCCC_FP_INFINITE = 1,
    CCCC_FP_NAN,
    CCCC_FP_NORMAL,
    CCCC_FP_SUBNORMAL,
    CCCC_FP_ZERO
};
static const int fp_codes[5] = {CCCC_FP_NAN, CCCC_FP_INFINITE, CCCC_FP_NORMAL,
                                CCCC_FP_SUBNORMAL, CCCC_FP_ZERO};

static const char *fpclass_builtin_name(FpClass row) {
    static const char *const names[] = {"isnan",       "isinf",   "signbit",
                                        "fpclassify",  "issignaling",
                                        "iseqsig",     "iseqsig"};
    return names[row];
}

#define FPC_APPLY(row, x)                                                      \
    ((row) == FPC_ISNAN     ? !!isnan(x)                                       \
     : (row) == FPC_ISINF   ? !!isinf(x)                                       \
     : (row) == FPC_SIGNBIT ? !!signbit(x)                                     \
     : fpclassify(x) == FP_NAN       ? CCCC_FP_NAN                             \
     : fpclassify(x) == FP_INFINITE  ? CCCC_FP_INFINITE                        \
     : fpclassify(x) == FP_SUBNORMAL ? CCCC_FP_SUBNORMAL                       \
     : fpclassify(x) == FP_ZERO      ? CCCC_FP_ZERO                            \
                                     : CCCC_FP_NORMAL)

static Type *fpclass_type(FpWidth width) {
    return width == FPW_FLOAT    ? ty_float
           : width == FPW_DOUBLE ? ty_double
                                 : ty_ldouble;
}

static bool is_floating_arg(Node *arg) {
    return is_flonum(arg->ty) || is_float16(arg->ty) || is_decimal(arg->ty);
}

static FpWidth fpclass_width(Node *arg) {
    if (arg->ty->kind == TY_FLOAT || is_float16(arg->ty))
        return FPW_FLOAT;
    return arg->ty->kind == TY_LDOUBLE ? FPW_LDOUBLE : FPW_DOUBLE;
}

// The classification function for one width, declared in the program on first
// use so that a native build emits its shim.
static Obj *fpclass_function(VirtualMachine *vm, FpClass row, FpWidth width) {
    char *name = arena_format(vm, "__cccc_%s_%c", fpclass_builtin_name(row),
                              "fdl"[width]);
    Scope *file = vm->compiler.comptime.in_macro_mode ? vm->compiler.comptime.macro_file_scope
                                             : vm->compiler.runtime_file_scope;
    if (!file)
        file = vm->compiler.scope;
    VarScopeNode *found = hashmap_get(&file->var_map, name);
    if (found && ((VarScope *)found)->var)
        return ((VarScope *)found)->var;

    register_fpclass_functions(vm); // there even under -ffreestanding
    Type *ty   = func_type(vm, ty_int);
    ty->params = copy_type(vm, fpclass_type(width));
    if (row >= FPC_ISEQSIG)
        ty->params->next = copy_type(vm, fpclass_type(width));
    Scope *saved       = vm->compiler.scope;
    vm->compiler.scope = file;
    Obj *fn            = new_gvar(vm, name, (int)strlen(name), ty);
    vm->compiler.scope = saved;
    fn->is_function    = true;
    fn->is_definition  = false;
    return fn;
}

// A call to the classification function for the argument's type, folded when it
// is constant. iseqsig has a second argument, y. A comptime call as either is
// left for cc_retype_fpclass.
static Node *fpclass_call(VirtualMachine *vm, FpClass row, Node *x, Node *y,
                          Token *tok) {
    add_type(vm, x);
    if (y)
        add_type(vm, y);
    bool    pending = is_dependent(x->ty) || (y && is_dependent(y->ty));
    FpWidth width   = FPW_DOUBLE;
    if (!pending) {
        // One floating argument is enough for iseqsig, and it sets the width.
        bool fx = is_floating_arg(x), fy = y && is_floating_arg(y);
        bool ok = !y ? fx
                     : (fx || is_integer(x->ty)) && (fy || is_integer(y->ty)) &&
                           (fx || fy || row == FPC_ISEQSIG_ANY);
        if (!ok)
            error_tok(vm, tok,
                      "non-floating-point argument in call to '__builtin_%s'",
                      fpclass_builtin_name(row));
        if (fx)
            width = fpclass_width(x);
        if (fy && (!fx || fpclass_width(y) > width))
            width = fpclass_width(y);
        x = new_cast(vm, x, fpclass_type(width));
        if (y)
            y = new_cast(vm, y, fpclass_type(width));
        // Constants are evaluated as double, which a wider long double
        // does not survive.
        bool inexact =
            width == FPW_LDOUBLE && LDBL_MANT_DIG > DBL_MANT_DIG;
        if (row <= FPC_CLASSIFY && !inexact && is_const_expr(vm, x)) {
            double v   = eval_double(vm, x);
            float  f   = (float)v;
            Node  *num = new_num(vm,
                                 width == FPW_FLOAT ? FPC_APPLY(row, f)
                                                    : FPC_APPLY(row, v),
                                 tok);
            num->ty    = ty_int;
            return num;
        }
    }
    Obj *fn = fpclass_function(vm, row, width);
    // A pending call may turn out to be any width.
    if (pending) {
        fpclass_function(vm, row, FPW_FLOAT);
        fpclass_function(vm, row, FPW_LDOUBLE);
    } else {
        fn->is_used = true;
    }
    Node *node = new_unary(vm, ND_FUNCALL, new_var_node(vm, fn, tok), tok);
    node->func_ty = fn->ty;
    node->ty      = ty_int;
    node->args    = x;
    x->next       = y;
    add_type(vm, node->lhs);
    if (pending)
        node_misc_mut(vm, node)->pending_fpclass = row + 1;
    return node;
}

Node *cc_retype_fpclass(VirtualMachine *vm, Node *call) {
    FpClass row = node_misc(call)->pending_fpclass - 1;
    Node   *x = call->args, *y = x->next;
    x->next   = NULL;
    Node *out = fpclass_call(vm, row, x, y, call->tok);
    out->next = call->next;
    return out;
}

// __builtin_fpclassify(nan, inf, normal, subnormal, zero, x)
static Node *builtin_fpclassify(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = skip(vm, tok->next, "(");
    Node *codes[5];
    bool  standard = true;
    for (int i = 0; i < 5; i++) {
        codes[i] = new_cast(vm, assign(vm, &tok, tok), ty_int);
        standard = standard && is_const_expr(vm, codes[i]) &&
                   eval(vm, codes[i]) == fp_codes[i];
        tok      = skip(vm, tok, ",");
    }
    Node *arg   = assign(vm, &tok, tok);
    *rest       = skip(vm, tok, ")");
    Node *class = fpclass_call(vm, FPC_CLASSIFY, arg, NULL, start);
    if (standard)
        return class;

    if (class->kind == ND_NUM) {
        for (int i = 0; i < 5; i++)
            if (class->val == fp_codes[i])
                return codes[i];
    }
    if (!vm->compiler.current_fn)
        error_tok(vm, start, "initializer element is not a compile-time "
                             "constant");
    Obj  *tmp    = new_lvar(vm, "", 0, ty_int);
    Node *result = codes[4];
    for (int i = 3; i >= 0; i--) {
        Node *cond = new_node(vm, ND_COND, start);
        node_ctl_mut(vm, cond)->cond =
            new_binary(vm, ND_EQ, new_var_node(vm, tmp, start),
                       new_num(vm, fp_codes[i], start), start);
        node_ctl_mut(vm, cond)->then = codes[i];
        node_ctl_mut(vm, cond)->els  = result;
        result = cond;
    }
    Node *set = new_binary(vm, ND_ASSIGN, new_var_node(vm, tmp, start), class,
                           start);
    Node *node = new_binary(vm, ND_COMMA, set, result, start);
    add_type(vm, node);
    return node;
}

static VarScope *declare_runtime_extern(VirtualMachine *vm, Obj *ext) {
    Obj   *var   = new_gvar(vm, ext->name, (int)strlen(ext->name), ext->ty);
    Scope *saved = vm->compiler.scope;
    var->is_static     = false;
    var->is_definition = false;
    var->tok           = ext->tok;
    vm->compiler.scope = vm->compiler.runtime_file_scope;
    VarScope *sc       = push_scope(vm, var->name, (int)strlen(var->name));
    sc->var            = var;
    vm->compiler.scope = saved;
    return sc;
}

Obj *cc_declare_runtime_extern(VirtualMachine *vm, Obj *ext) {
    return declare_runtime_extern(vm, ext)->var;
}

// C leaves the access undefined, and clang drops it.
static void refuse_atomic_member(VirtualMachine *vm, Token *tok, Type *ty) {
    const char *kind = ty && ty->kind == TY_UNION ? "union" : "struct";
    const char *what = "a member of an _Atomic %s cannot be accessed; copy the "
                       "%s to a plain one first";
    if (!vm->collect_errors ||
        !error_tok_recover(vm, tok, (char *)what, kind, kind))
        error_tok(vm, tok, (char *)what, kind, kind);
}

// Create a node representing a struct member access, such as foo.bar
// where foo is a struct and bar is a member name.
//
// C has a feature called "anonymous struct" which allows a struct to
// have another unnamed struct as a member like this:
//
//   struct { struct { int a; }; int b; } x;
//
// The members of an anonymous struct belong to the outer struct's
// member namespace. Therefore, in the above example, you can access
// member "a" of the anonymous struct as "x.a".
//
// This function takes care of anonymous structs.
Node *cc_member_ref(VirtualMachine *vm, Node *node, Token *tok) {
    add_type(vm, node);

    // Looked up by cc_retype, from the member name in `tok`.
    if (is_dependent(node->ty)) {
        Node *open = new_unary(vm, ND_MEMBER, node, tok);
        open->ty   = ty_comptime;
        return open;
    }

    // If the base expression has error type, propagate it
    if (node->ty && is_error_type(node->ty)) {
        Node *err_node = new_node(vm, ND_MEMBER, tok);
        err_node->ty   = ty_error;
        return err_node;
    }

    if (node->ty->kind != TY_STRUCT && node->ty->kind != TY_UNION) {
        if (vm->collect_errors &&
            error_tok_recover(vm, node->tok, "not a struct nor a union")) {
            Node *err_node = new_node(vm, ND_MEMBER, tok);
            err_node->ty   = ty_error;
            return err_node;
        }
        error_tok(vm, node->tok, "not a struct nor a union");
    }

    bool atomic = node->ty->is_atomic;
    Type *ty = node->ty;

    // A qualified copy (e.g. "const struct S *") made while the tag S was
    // still incomplete keeps its own empty member list; the canonical tag it
    // was copied from (origin) is completed in place when S is later defined.
    // Follow the origin chain to reach that completed definition so member
    // lookup succeeds.  The const-ness of the access is taken from the
    // original node->lhs->ty in add_type, so dropping qualifiers here is safe.
    while (ty->size < 0 && ty->origin &&
           (ty->origin->kind == TY_STRUCT || ty->origin->kind == TY_UNION))
        ty = ty->origin;

    for (;;) {
        Member *mem = get_struct_member(ty, tok);
        if (!mem) {
            MemberHook *hook = cc_find_member_hook(vm, ty, tok);
            char *what = ty->size < 0 ? "member '%.*s' of an incomplete type"
                         : hook && hook->is_method
                             ? arena_format(vm,
                                            "'%%.*s' is a method; call it, or "
                                            "name the function '%s'",
                                            obj_display_name(hook->fn))
                         : vm->compiler.comptime.in_macro_mode &&
                                 equal(tok->next, "(")
                             ? "no such member '%.*s'; comptime functions "
                               "cannot call methods"
                             : "no such member '%.*s'";
            if (vm->collect_errors &&
                error_tok_recover(vm, tok, what, tok->len, tok->loc)) {
                Node *err_node = new_node(vm, ND_MEMBER, tok);
                err_node->ty   = ty_error;
                return err_node;
            }
            error_tok(vm, tok, what, tok->len, tok->loc);
        }
        if (atomic && !vm->compiler.unevaluated)
            refuse_atomic_member(vm, tok, node->ty);
        node         = new_unary(vm, ND_MEMBER, node, tok);
        node->member = mem;
        if (mem->name)
            break;
        atomic = mem->ty->is_atomic;
        ty = mem->ty;
    }
    return node;
}

static Node *funcall(VirtualMachine *vm, Token **rest, Token *tok, Node *fn,
                     Node *recv);
static Node *object_ref(VirtualMachine *vm, Obj *fn, Token *tok);

// The receiver as the method's first argument: its address or its value, as the
// first parameter asks. A temporary has no address, so it is copied first.
static Node *method_receiver(VirtualMachine *vm, Obj *method, Node *recv,
                             Token *tok) {
    if (method->ty->params->kind != TY_PTR)
        return recv;
    if (recv->kind == ND_DEREF)
        return recv->lhs;
    if (node_is_lvalue(recv, 0))
        return new_unary(vm, ND_ADDR, recv, tok);
    Obj  *copy = new_lvar(vm, "", 0, unqualified(vm, recv->ty));
    Node *set  = new_binary(vm, ND_ASSIGN, new_var_node(vm, copy, tok), recv,
                            tok);
    return new_binary(vm, ND_COMMA, set,
                      new_unary(vm, ND_ADDR, new_var_node(vm, copy, tok), tok),
                      tok);
}

// `recv.name(args)` where `name` is no member of recv's struct: a call of the
// method of that name, or the result of the comptime hook registered for it.
// NULL when there is neither.
static Node *member_hook_call(VirtualMachine *vm, Token **rest, Node *recv,
                              Token *name) {
    if (!vm->compiler.num_member_hooks || !equal(name->next, "("))
        return NULL;
    add_type(vm, recv);
    Type *ty = recv->ty;
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        return NULL;
    while (ty->size < 0 && ty->origin &&
           (ty->origin->kind == TY_STRUCT || ty->origin->kind == TY_UNION))
        ty = ty->origin;
    if (get_struct_member(ty, name))
        return NULL;
    MemberHook *hook = cc_find_member_hook(vm, ty, name);
    if (!hook)
        return NULL;
    if (hook->is_static)
        error_tok(vm, name,
                  "'%.*s' is a static method; call it through the type",
                  name->len, name->loc);
    if (hook->is_method) {
        Node *arg = method_receiver(vm, hook->fn, recv, name);
        return funcall(vm, rest, name->next->next,
                       object_ref(vm, hook->fn, name), arg);
    }
    if (vm->compiler.in_type_lookahead)
        return NULL;

    Token *tok  = name->next->next;
    Node   head = {};
    Node  *cur  = &head;
    int    argc = 0;
    while (!equal(tok, ")")) {
        if (argc)
            tok = skip(vm, tok, ",");
        Node *arg = assign(vm, &tok, tok);
        add_type(vm, arg);
        cur = cur->next = arg;
        argc++;
    }
    *rest = skip(vm, tok, ")");
    return cc_member_hook_call(vm, hook->fn, recv, head.next, argc, name);
}

// `s.f++` on a bit-field: `p = &s, p->f = (old = p->f) + addend, old`.
// The stored value is cut to the field's width, so it does not give the old one.
static Node *bitfield_inc_dec(VirtualMachine *vm, Node *node, Token *tok,
                              int addend) {
    Type *ty   = unqualified(vm, node->ty);
    Obj  *p    = new_lvar(vm, "", 0, pointer_to(vm, node->lhs->ty));
    Obj  *old  = new_lvar(vm, "", 0, ty);
    Node *addr = new_unary(vm, ND_ADDR, node->lhs, tok);
    addr->rmw_addr_feeds_temp = true;
    Node *field[2];
    for (int i = 0; i < 2; i++) {
        field[i] = new_unary(
            vm, ND_MEMBER,
            new_unary(vm, ND_DEREF, new_var_node(vm, p, tok), tok), tok);
        field[i]->member                            = node->member;
        node_chk_mut(vm, field[i]->lhs)->rmw_lvalue = node->lhs;
    }
    Node *set =
        new_binary(vm, ND_ASSIGN, new_var_node(vm, p, tok), addr, tok);
    Node *save  = new_binary(vm, ND_ASSIGN, new_var_node(vm, old, tok),
                             field[0], tok);
    Node *sum   = new_cast(
        vm, new_add(vm, save, new_num(vm, addend, tok), tok), ty);
    Node *store = new_binary(vm, ND_ASSIGN, field[1], sum, tok);
    Node *seq   = new_binary(vm, ND_COMMA, set, store, tok);
    seq  = new_binary(vm, ND_COMMA, seq, new_var_node(vm, old, tok), tok);
    seq  = new_cast(vm, seq, ty);
    seq->is_inc_dec_result = true;
    return seq;
}

// Convert A++ to `(typeof A)((A += 1) - 1)`
static Node *new_inc_dec(VirtualMachine *vm, Node *node, Token *tok,
                         int addend) {
    add_type(vm, node);
    check_assignable(vm, node);
    if (node->ty->kind == TY_STRUCT || node->ty->kind == TY_UNION) {
        Node *one = new_num(vm, 1, tok);
        return to_assign_post(vm, addend > 0 ? new_add(vm, node, one, tok)
                                             : new_sub(vm, node, one, tok));
    }
    if (node->kind == ND_MEMBER && node->member && node->member->is_bitfield &&
        !node->ty->is_atomic)
        return bitfield_inc_dec(vm, node, tok, addend);
    // A _Bool store saturates to 0/1 and `+ 1` absorbs a vector's small
    // elements, so the old value cannot be rebuilt from the new one:
    // `p = &A, old = *p, *p += addend, old`.
    if (node->ty->kind == TY_BOOL ||
        (node->ty->is_vector && !node->ty->is_atomic)) {
        Obj  *p                = new_lvar(vm, "", 0, pointer_to(vm, node->ty));
        Obj  *old              = new_lvar(vm, "", 0, unqualified(vm, node->ty));
        Node *addr             = new_unary(vm, ND_ADDR, node, tok);
        addr->is_rmw_temp_addr = true;
        addr->rmw_addr_feeds_temp = true;
        Node *set =
            new_binary(vm, ND_ASSIGN, new_var_node(vm, p, tok), addr, tok);
        Node *save = new_binary(
            vm, ND_ASSIGN, new_var_node(vm, old, tok),
            new_unary(vm, ND_DEREF, new_var_node(vm, p, tok), tok), tok);
        Node *deref = new_unary(vm, ND_DEREF, new_var_node(vm, p, tok), tok);
        Node *one   = new_num(vm, 1, tok);
        Node *store = to_assign(vm, addend > 0 ? new_add(vm, deref, one, tok)
                                               : new_sub(vm, deref, one, tok));
        Node *seq = new_binary(vm, ND_COMMA, set, save, tok);
        seq       = new_binary(vm, ND_COMMA, seq, store, tok);
        return new_binary(vm, ND_COMMA, seq, new_var_node(vm, old, tok), tok);
    }
    Node *rmw =
        to_assign_post(vm, new_add(vm, node, new_num(vm, addend, tok), tok));
    if (rmw->kind == ND_STMT_EXPR && rmw->is_atomic_rmw)
        return rmw;
    Node *cast = new_cast(vm, new_add(vm, rmw, new_num(vm, -addend, tok), tok),
                          unqualified(vm, node->ty));
    // let the a native build serializer recognise this shape and drop the
    // dead `+ -addend` value-reconstruction term in a discard context.
    cast->is_inc_dec_result = true;
    return cast;
}

// &n for an operand a pointer parameter takes by address. An rvalue is copied
// into a hidden local first: `(tmp = n, &tmp)`.
Node *addr_of_operand(VirtualMachine *vm, Node *n, Token *tok) {
    add_type(vm, n);
    if (node_is_lvalue(n, LV_TEMP_COMMA))
        return new_unary(vm, ND_ADDR, n, tok);
    Obj  *tmp = new_lvar(vm, "", 0, n->ty);
    Node *set = new_binary(vm, ND_ASSIGN, new_var_node(vm, tmp, tok), n, tok);
    return new_binary(vm, ND_COMMA, set,
                      new_unary(vm, ND_ADDR, new_var_node(vm, tmp, tok), tok),
                      tok);
}

static Type *compound_literal_type(VirtualMachine *vm, Token **rest, Token *tok,
                                   VarAttr *attr) {
    bool saw_register = false;
    bool saw_auto     = false;
    for (Token *p = tok; !equal(p, ")") && p->kind != TK_EOF; p = p->next) {
        DeclKw dk = declspec_kw(p);
        if (dk == DK_REGISTER)
            saw_register = true;
        else if (dk == DK_AUTO || dk == DK_AUTO_TYPE)
            saw_auto = true;
    }

    Type *ty = declspec(vm, &tok, tok, attr);
    if (attr->cleanup_fn) {
        cleanup_on_type(vm, attr->cleanup_tok);
        attr->cleanup_fn = NULL;
    }

    if (saw_auto || attr->is_typedef || attr->is_extern || attr->is_inline ||
        attr->is_block_var)
        error_tok(vm, tok, "invalid storage class in compound literal");
    if ((saw_register || attr->is_static || attr->is_tls ||
         attr->is_constexpr) &&
        vm->compiler.c_std < CCCC_STD_C23)
        error_tok(vm, tok,
                  "compound literal storage classes are only available in C23");

    ty = abstract_declarator(vm, rest, tok, ty);
    reject_type_name_attrs(vm, *rest);
    queue_type_name_attrs(vm, ty);
    if (attr->is_constexpr) {
        ty           = copy_type(vm, ty);
        ty->is_const = true;
    }
    return ty;
}

bool is_compound_literal_head(VirtualMachine *vm, Token *tok) {
    if (!equal(tok, "(") || !is_type_name_start(vm, tok->next))
        return false;

    int depth = 1;
    for (Token *p = tok->next; p && p->kind != TK_EOF; p = p->next) {
        if (equal(p, "("))
            depth++;
        else if (equal(p, ")")) {
            depth--;
            if (depth == 0)
                return equal(p->next, "{");
        }
    }
    return false;
}

// "__builtin_offsetof" "(" type-name "," ident ("." ident | "[" expr "]")* ")"
// Builds `(size_t)&((type *)0)->designator`.
static Node *builtin_offsetof(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = skip(vm, tok->next, "(");
    Type *ty     = typename(vm, &tok, tok);
    tok          = skip(vm, tok, ",");

    Node *base = new_cast(vm, new_num(vm, 0, start), pointer_to(vm, ty));
    Node *node = new_unary(vm, ND_DEREF, base, start);
    for (bool first = true;; first = false) {
        if (first || consume(vm, &tok, tok, ".")) {
            if (tok->kind != TK_IDENT)
                error_tok(vm, tok, "expected a member name");
            node = cc_member_ref(vm, node, tok);
            tok  = tok->next;
        } else if (consume(vm, &tok, tok, "[")) {
            add_type(vm, node);
            if (node->ty->kind != TY_ARRAY)
                error_tok(vm, tok, "'offsetof' subscript needs an array member");
            Node *index = expr(vm, &tok, tok);
            tok         = skip(vm, tok, "]");
            node        = new_unary(vm, ND_DEREF,
                                    new_element_add(vm, node, index, start),
                                    start);
        } else {
            break;
        }
        add_type(vm, node);
        if (node->kind == ND_MEMBER && node->member && node->member->is_bitfield)
            error_tok(vm, node->tok, "'offsetof' of a bit-field");
    }
    *rest = skip(vm, tok, ")");
    return new_cast(vm, new_unary(vm, ND_ADDR, node, start), ty_ulong);
}

// `void` and function types are allowed, as a GNU extension.
static void check_sizeof_operand(VirtualMachine *vm, Token *tok, Type *ty,
                                 const char *op) {
    if (ty->kind == TY_FUNC)
        warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                 "invalid application of '%s' to a function type", op);
    else if (ty->kind != TY_VOID && type_is_incomplete(ty))
        error_tok(vm, tok, "'%s' of an incomplete type", op);
}

void cc_reject_bitfield_operand(VirtualMachine *vm, Token *tok, Node *node,
                                const char *op) {
    if (is_bitfield_member(node))
        error_tok(vm, tok, "cannot apply '%s' to a bitfield", op);
}

// A function designator operand of sizeof/_Alignof/typeof does not decay.
Type *undecayed_type(Node *node) {
    if (node->kind == ND_VAR && node->var->ty->kind == TY_FUNC)
        return node->var->ty;
    return node->ty;
}

// gcc and clang differ on x86_64, where gcc is the system compiler.
#ifdef __x86_64__
#define FUNCTION_ALIGN 1
#else
#define FUNCTION_ALIGN 4
#endif

static int operand_alignof(Type *ty) {
    return ty->kind == TY_FUNC ? FUNCTION_ALIGN : type_alignof(ty);
}

static void check_alignof_operand(VirtualMachine *vm, Token *tok, Type *ty) {
    if (ty->kind == TY_ARRAY && ty->array_len < 0)
        warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                 "'_Alignof' of an array of unknown size is an extension");
    else
        check_sizeof_operand(vm, tok, ty, "_Alignof");
}

// `$k` in a quote template parses as the argument itself, so that checks and
// conversions around it see what it stands for.
static Node *quoted_arg_use(VirtualMachine *vm, Node *arg) {
    Node *use                          = node_clone(vm, arg);
    use->next                          = NULL;
    use->list_link                     = 0;
    use->is_quote_placed               = false;
    node_misc_mut(vm, use)->quoted_arg = arg;
    return vm->compiler.unevaluated ? use
                                    : vm->comptime_hooks->quoted_arg_use(vm, use);
}

static Node *primary(VirtualMachine *vm, Token **rest, Token *tok);

// postfix = "(" type-name ")" "{" initializer-list "}"
//         = ident "(" func-args ")" postfix-tail*
//         | primary postfix-tail*
//
// postfix-tail = "[" expr "]"
//              | "(" func-args ")"
//              | "." ident
//              | "->" ident
//              | "++"
//              | "--"
// A `static inline` function is only emitted once something references it.
void mark_function_referenced(VirtualMachine *vm, Obj *fn) {
    if (!fn->is_function)
        return;
    if (vm->compiler.liveness_known) // quoted code, after the parse
        cc_mark_live(vm, fn);
    else if (vm->compiler.current_fn)
        arena_strarray_push(vm, &obj_fn_mut(vm, vm->compiler.current_fn)->refs, fn->name);
    else
        fn->is_root = true;
}

// A use of the variable or function `obj` at `tok`.
static Node *object_ref(VirtualMachine *vm, Obj *obj, Token *tok) {
    mark_function_referenced(vm, obj);
    obj->is_used = true;
    if (obj->is_deprecated)
        warn_deprecated_use(vm, tok, obj_display_name(obj),
                            obj_attr(obj)->deprecated_msg);
    return new_var_node(vm, obj, tok);
}

// The object of the literal `(T){...}` or `T(...)`, whose "{" or "(" is `tok`.
static Node *literal_object(VirtualMachine *vm, Token **rest, Token *tok,
                            Type *ty, const VarAttr *attr, Token *start) {
    // A compound literal used inside a global/static initializer must
    // itself resolve to a constant, even when it has no explicit
    // storage-class specifier and lexical scope isn't file scope (e.g.
    // `static struct P b = (struct P){5,6};` inside a function) --
    // in_const_gvar_init forces the anonymous-constant-global path here
    // instead of materializing a real (nonsensical) auto-storage local
    //.
    bool is_constexpr = attr->is_constexpr ||
                        (vm->compiler.in_constexpr_init &&
                         !vm->compiler.unevaluated);
    if (vm->compiler.scope->next == NULL || attr->is_static || is_constexpr ||
        attr->is_tls ||
        vm->compiler.in_const_gvar_init) {
        Obj *var                 = new_anon_gvar(vm, ty);
        var->is_constexpr        = is_constexpr;
        var->is_static           = attr->is_static || is_constexpr;
        var->is_tls              = attr->is_tls;
        var->is_local_symbol     = vm->compiler.scope->next != NULL;
        var->is_compound_literal = true;
        var->tok                 = start;
        gvar_initializer(vm, rest, tok, var);
        return new_var_node(vm, var, start);
    } else {
        Obj *var = new_lvar(vm, "", 0, ty);
        var->is_compound_literal = true;
        // Typed as an initialization, so a const literal accepts its own
        // initializer.
        Obj *outer                    = vm->compiler.initializing_var;
        vm->compiler.initializing_var = var;
        Node *lhs = lvar_initializer(vm, rest, tok, var);
        add_type(vm, lhs);
        vm->compiler.initializing_var = outer;
        if (type_contains_vla(ty))
            lhs = new_binary(vm, ND_COMMA, compute_vla_size(vm, ty, start),
                             lhs, start);
        return new_binary(vm, ND_COMMA, lhs, new_var_node(vm, var, start),
                          start);
    }
}

static Node *postfix(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node;

    if (is_compound_literal_head(vm, tok)) {
        // Compound literal
        Token *start = tok;
        if (vm->compiler.c_std < CCCC_STD_C99)
            warn_tok(vm, start, CCCC_WARN_PEDANTIC,
                     "compound literals are a C99 extension");
        VarAttr attr = {};
        Type   *ty   = compound_literal_type(vm, &tok, tok->next, &attr);
        tok          = skip(vm, tok, ")");
        // `(T[]){...}` is completed by its initializer.
        if (ty->kind != TY_ARRAY && type_is_incomplete(ty))
            error_tok(vm, start, "compound literal of incomplete type");
        if (ty->kind == TY_VLA)
            error_tok(vm, start,
                      "a compound literal array must have a constant length");

        node = literal_object(vm, rest, tok, ty, &attr, start);
        // a compound literal is a postfix-expression like any other
        // -- `.member` / `[index]` / `->member` bind tighter than any unary
        // operator above it (C99 6.5.2p5), so it must run through the same
        // tail loop primary()-based expressions get. This used to return
        // directly from each literal branch, making `(struct P){30,12}.x`
        // a syntax error ("expected ','") even though real compilers accept
        // it; only the parenthesized spelling parsed. The initializers left
        // *rest just past the literal's closing '}' -- resume there.
        tok = *rest;
    } else if (starts_block_literal(vm, tok)) {
        node = block_literal(vm, &tok, tok);
    } else {
        node = primary(vm, &tok, tok);
    }

    for (;;) {
        Token             *after;
        const OperatorDef *op = cc_operator_at(vm, tok, OP_POSTFIX, &after);
        if (op) {
            node = cc_operator_use(vm, op, node, NULL, tok);
            tok  = after;
            continue;
        }

        if (equal(tok, "(")) {
            // Check if this is a block invocation
            add_type(vm, node);
            if (node->ty && node->ty->kind == TY_BLOCK) {
                // Block invocation: create ND_BLOCK_CALL
                Token *start = tok;
                tok          = tok->next; // Skip '('

                // Parse arguments
                Node      head = {};
                Node     *cur  = &head;
                CallCheck cc;
                bool      parsed_arg = false;
                call_check_begin(&cc, node->ty);
                while (!equal(tok, ")")) {
                    if (parsed_arg)
                        tok = skip(vm, tok, ",");
                    parsed_arg = true;
                    cc_reject_keyed_arg(
                        vm, tok,
                        "keyed arguments need a direct call to a function");
                    Node *arg  = assign(vm, &tok, tok);
                    add_type(vm, arg);
                    arg = call_check_arg(vm, &cc, arg, tok);
                    if (arg)
                        cur = cur->next = arg;
                }
                call_check_end(vm, &cc, tok, cur);
                tok        = tok->next; // Skip ')'

                Node *call = new_node(vm, ND_BLOCK_CALL, start);
                call->lhs  = node;
                call->args = head.next;
                call->ty   = node->ty->return_ty
                                 ? unqualified(vm, node->ty->return_ty)
                                 : ty_void;
                node       = call;
            } else {
                node = funcall(vm, &tok, tok->next, node, NULL);
            }
            continue;
        }

        if (equal(tok, "[") &&
            !(vm->compiler.in_bitfield_width && equal(tok->next, "["))) {
            // x[y] is short for *(x+y)
            Token *start = tok;
            Node  *idx   = expr(vm, &tok, tok->next);

            // Try to recover if ']' is missing
            if (!equal(tok, "]")) {
                if (vm->collect_errors &&
                    error_tok_recover(vm, tok, "expected ']'")) {
                    // Use index 0 as placeholder and continue
                    idx = new_num(vm, 0, tok);
                } else {
                    tok = skip(vm, tok, "]");
                }
            } else {
                tok = tok->next;
            }

            Node *made = cc_overloaded_subscript(vm, node, idx, start);
            if (made) {
                node = made;
                continue;
            }
            reject_vector(vm, idx, start);
            bool rvalue = false;
            Node *vec   = vector_subscript(vm, node, &rvalue, start);
            node        = new_unary(vm, ND_DEREF,
                                    new_element_add(vm, vec, idx, start), start);
            vector_element_type(vm, vec, node);
            if (rvalue) {
                add_type(vm, node);
                node = new_cast(vm, node, unqualified(vm, node->ty));
            }
            continue;
        }

        if (equal(tok, ".")) {
            Node *hooked = member_hook_call(vm, &tok, node, tok->next);
            if (hooked) {
                node = hooked;
                continue;
            }
            node = cc_member_ref(vm, node, tok->next);
            tok  = tok->next->next;
            continue;
        }

        if (equal(tok, "->")) {
            // x->y is short for (*x).y
            Node *deref  = new_unary(vm, ND_DEREF, node, tok);
            Node *hooked = member_hook_call(vm, &tok, deref, tok->next);
            if (hooked) {
                node = hooked;
                continue;
            }
            node = cc_member_ref(vm, deref, tok->next);
            tok  = tok->next->next;
            continue;
        }

        if (equal(tok, "++")) {
            node = new_inc_dec(vm, node, tok, 1);
            tok  = tok->next;
            continue;
        }

        if (equal(tok, "--")) {
            node = new_inc_dec(vm, node, tok, -1);
            tok  = tok->next;
            continue;
        }

        *rest = tok;
        return node;
    }
}

static const char *skip_format_flags(const char *p) {
    return p + strspn(p, "-+ #0'");
}

// Expected argument types for format string validation
enum {
    FMT_EXPECT_INT,
    FMT_EXPECT_UINT,
    FMT_EXPECT_DOUBLE,
    FMT_EXPECT_STRING,    // char*
    FMT_EXPECT_POINTER,   // void*
    FMT_EXPECT_INT_PTR,   // int* (for %n, scanf %d)
    FMT_EXPECT_UINT_PTR,  // unsigned int* (scanf %u, %x)
    FMT_EXPECT_FLOAT_PTR, // float* (scanf %f)
    // length-modifier-aware printf variants
    FMT_EXPECT_LONG,    // %ld, %lld, %jd, %td
    FMT_EXPECT_ULONG,   // %lu, %llu, %zu, %ju
    FMT_EXPECT_LDOUBLE, // %Lf, %Le, %Lg, %La
    // length-modifier-aware scanf pointer variants
    FMT_EXPECT_LONG_PTR,    // scanf %ld → long *
    FMT_EXPECT_ULONG_PTR,   // scanf %lu, %zu → unsigned long *
    FMT_EXPECT_SHORT_PTR,   // scanf %hd → short *
    FMT_EXPECT_SCHAR_PTR,   // scanf %hhd → char *
    FMT_EXPECT_LDOUBLE_PTR, // scanf %Lf → long double *
    // decimal length-modifier variants (%Hf/%Df/%DDf)
    FMT_EXPECT_DECIMAL32,      // %Hf
    FMT_EXPECT_DECIMAL64,      // %Df
    FMT_EXPECT_DECIMAL128,     // %DDf
    FMT_EXPECT_DECIMAL32_PTR,  // scanf %Hf → _Decimal32 *
    FMT_EXPECT_DECIMAL64_PTR,  // scanf %Df → _Decimal64 *
    FMT_EXPECT_DECIMAL128_PTR, // scanf %DDf → _Decimal128 *
    // %ln/%lln/%Ln/%jn/%zn/%tn -- an 8-byte integer pointer of either
    // signedness. `%n` has no signed/unsigned conversion split (it just
    // writes the byte count), and gcc/clang -Wformat accept `long *` and
    // `unsigned long *` interchangeably here, rejecting only a narrower
    // pointer. Distinct from FMT_EXPECT_LONG_PTR (which asserts signed).
    FMT_EXPECT_LONG_PTR_ANYSIGN,
};

#define MAX_FMT_ARGS 64

static const char *fmt_type_names[] = {"int",
                                       "unsigned int",
                                       "double",
                                       "char *",
                                       "void *",
                                       "int *",
                                       "unsigned int *",
                                       "float *",
                                       "long",
                                       "unsigned long",
                                       "long double",
                                       "long *",
                                       "unsigned long *",
                                       "short *",
                                       "char *",
                                       "long double *",
                                       "_Decimal32",
                                       "_Decimal64",
                                       "_Decimal128",
                                       "_Decimal32 *",
                                       "_Decimal64 *",
                                       "_Decimal128 *",
                                       "long *"};

// Validate format string arguments for __attribute__((format(...)))
static void validate_format_call(VirtualMachine *vm, Token *tok, Type *func_ty,
                                 Node *args) {
    if (!type_attrs(func_ty)->format_style)
        return;

    // Walk to the format string argument (0-based index)
    Node *fmt_arg = args;
    int   idx     = 0;
    while (fmt_arg && idx < type_attrs(func_ty)->format_string_index - 1) {
        fmt_arg = fmt_arg->next;
        idx++;
    }

    if (!fmt_arg)
        return;

    // String literals may be wrapped in ND_CAST for array-to-pointer decay
    if (fmt_arg->kind == ND_CAST)
        fmt_arg = fmt_arg->lhs;

    // Only an array that cannot change holds the text the call will use.
    Obj *text = fmt_arg->kind == ND_VAR ? fmt_arg->var : NULL;
    if (!text || !text->init_data || text->ty->kind != TY_ARRAY ||
        (!text->is_string_literal && !text->ty->base->is_const))
        return;

    const char *fmt   = fmt_arg->var->init_data;
    int         style = type_attrs(func_ty)->format_style;

    // Count variadic args
    Node *vararg      = args;
    int   vararg_idx  = 0;
    int   num_varargs = 0;
    while (vararg) {
        vararg_idx++;
        if (vararg_idx >= type_attrs(func_ty)->format_fmt_first_arg)
            num_varargs++;
        vararg = vararg->next;
    }

    // Parse format string and collect expected types
    int         fmt_count = 0;
    int         expected[MAX_FMT_ARGS];
    int         num_expected = 0;

    const char *p            = fmt;
    while (*p && num_expected < MAX_FMT_ARGS) {
        if (*p == '%') {
            p++;
            if (*p == '%') {
                p++;
                continue;
            }
            p = skip_format_flags(p);

            // scanf's `*` reads the input and stores nothing.
            int  expected_before = num_expected, count_before = fmt_count;
            bool suppressed      = style != 1 && *p == '*';
            if (*p == '*') {
                expected[num_expected++] = FMT_EXPECT_INT;
                fmt_count++;
                p++;
            }
            while (*p >= '0' && *p <= '9')
                p++;
            if (*p == '.') {
                p++;
                if (*p == '*') {
                    expected[num_expected++] = FMT_EXPECT_INT;
                    fmt_count++;
                    p++;
                } else {
                    while (*p >= '0' && *p <= '9')
                        p++;
                }
            }
            // Capture length modifier (h, hh, l, ll, L, z, j, t, and the
            // decimal modifiers H, D, DD)
            const char *mod_start = p;
            while (*p == 'h' || *p == 'l' || *p == 'L' || *p == 'z' ||
                   *p == 'j' || *p == 't' || *p == 'H' || *p == 'D')
                p++;
            int  mod_len = (int)(p - mod_start);
            char mod0    = mod_len > 0 ? mod_start[0] : 0;
            char mod1    = mod_len > 1 ? mod_start[1] : 0;
            // mod: 0=none,1=hh,2=h,3=l,4=ll,5=L,6=z,7=j,8=t,
            //      9=H(_Decimal32),10=D(_Decimal64),11=DD(_Decimal128)
            int mod = 0;
            if (mod_len == 0)
                mod = 0;
            else if (mod0 == 'h' && mod1 == 'h')
                mod = 1;
            else if (mod0 == 'h')
                mod = 2;
            else if (mod0 == 'l' && mod1 == 'l')
                mod = 4;
            else if (mod0 == 'l')
                mod = 3;
            else if (mod0 == 'L')
                mod = 5;
            else if (mod0 == 'z')
                mod = 6;
            else if (mod0 == 'j')
                mod = 7;
            else if (mod0 == 't')
                mod = 8;
            else if (mod0 == 'H')
                mod = 9;
            else if (mod0 == 'D' && mod1 == 'D')
                mod = 11;
            else if (mod0 == 'D')
                mod = 10;
            bool mod_is_decimal = (mod == 9 || mod == 10 || mod == 11);

            if (*p) {
                char c = *p;
                // A decimal length modifier only makes sense on a floating
                // conversion; %Dd, %Da, etc. are diagnosed here rather than
                // silently falling through to the integer/hex-float default.
                if (mod_is_decimal && c != 'f' && c != 'F' && c != 'e' &&
                    c != 'E' && c != 'g' && c != 'G')
                    warn_tok(vm, tok, CCCC_WARN_FORMAT,
                             "conversion '%c' does not accept a decimal "
                             "length modifier",
                             c);
                if (style == 1) {
                    switch (c) {
                        case 'd':
                        case 'i':
                        case 'c':
                            // l/ll/j/t → long; h/hh/none → int (promoted).
                            // L on an integer conversion is the GNU
                            // pre-C99 spelling of ll (glibc accepts %Ld), so
                            // it expects `long` too -- %Lc is nonsense glibc
                            // rejects, an over-approximation in a warning path
                            // costs nothing.
                            if (mod == 3 || mod == 4 || mod == 5 || mod == 7 ||
                                mod == 8)
                                expected[num_expected++] = FMT_EXPECT_LONG;
                            else
                                expected[num_expected++] = FMT_EXPECT_INT;
                            break;
                        case 'u':
                        case 'o':
                        case 'x':
                        case 'X':
                            // l/ll/z/j → unsigned long; h/hh/none → unsigned
                            // int (promoted).: L == ll here too.
                            if (mod == 3 || mod == 4 || mod == 5 || mod == 6 ||
                                mod == 7)
                                expected[num_expected++] = FMT_EXPECT_ULONG;
                            else
                                expected[num_expected++] = FMT_EXPECT_UINT;
                            break;
                        case 'f':
                        case 'F':
                        case 'e':
                        case 'E':
                        case 'g':
                        case 'G':
                        case 'a':
                        case 'A':
                            // L → long double; H/D/DD → _Decimal32/64/128;
                            // none → double (float promoted)
                            if (mod == 5)
                                expected[num_expected++] = FMT_EXPECT_LDOUBLE;
                            else if (mod == 9)
                                expected[num_expected++] = FMT_EXPECT_DECIMAL32;
                            else if (mod == 10)
                                expected[num_expected++] = FMT_EXPECT_DECIMAL64;
                            else if (mod == 11)
                                expected[num_expected++] =
                                    FMT_EXPECT_DECIMAL128;
                            else
                                expected[num_expected++] = FMT_EXPECT_DOUBLE;
                            break;
                        case 's':
                            expected[num_expected++] = FMT_EXPECT_STRING;
                            break;
                        case 'p':
                            expected[num_expected++] = FMT_EXPECT_POINTER;
                            break;
                        case 'n':
                            // %n honours the length modifier -- but
                            // unlike %d/%u it has no signed/unsigned split, so
                            // an 8-byte target of either signedness passes,
                            // matching gcc/clang -Wformat. %hhn→char*,
                            // %hn→short* (both already sign-agnostic),
                            // %ln/%lln/%Ln/%jn/%zn/%tn→long*-or-unsigned-long*.
                            // %Ln == %lln (the GNU rule). Bare %n stays
                            // lenient (int*/char*/short*/long* all pass).
                            if (mod == 1)
                                expected[num_expected++] = FMT_EXPECT_SCHAR_PTR;
                            else if (mod == 2)
                                expected[num_expected++] = FMT_EXPECT_SHORT_PTR;
                            else if (mod == 3 || mod == 4 || mod == 5 ||
                                     mod == 6 || mod == 7 || mod == 8)
                                expected[num_expected++] =
                                    FMT_EXPECT_LONG_PTR_ANYSIGN;
                            else
                                expected[num_expected++] = FMT_EXPECT_INT_PTR;
                            break;
                        default:
                            expected[num_expected++] = FMT_EXPECT_INT;
                            break;
                    }
                } else if (style == 2) {
                    switch (c) {
                        case 'd':
                        case 'i':
                            // L == ll here too (scanf %Ld → long long*,
                            // matching glibc; this checker doesn't distinguish
                            // long from long long, same as mod == 4).
                            if (mod == 3 || mod == 4 || mod == 5 || mod == 7 ||
                                mod == 8)
                                expected[num_expected++] = FMT_EXPECT_LONG_PTR;
                            else if (mod == 2)
                                expected[num_expected++] = FMT_EXPECT_SHORT_PTR;
                            else if (mod == 1)
                                expected[num_expected++] = FMT_EXPECT_SCHAR_PTR;
                            else
                                expected[num_expected++] = FMT_EXPECT_INT_PTR;
                            break;
                        case 'u':
                        case 'o':
                        case 'x':
                        case 'X':
                            if (mod == 3 || mod == 4 || mod == 5 || mod == 6 ||
                                mod == 7)
                                expected[num_expected++] = FMT_EXPECT_ULONG_PTR;
                            else
                                expected[num_expected++] = FMT_EXPECT_UINT_PTR;
                            break;
                        case 'f':
                        case 'F':
                        case 'e':
                        case 'E':
                        case 'g':
                        case 'G':
                        case 'a':
                        case 'A':
                            if (mod == 5)
                                expected[num_expected++] =
                                    FMT_EXPECT_LDOUBLE_PTR;
                            else if (mod == 9)
                                expected[num_expected++] =
                                    FMT_EXPECT_DECIMAL32_PTR;
                            else if (mod == 10)
                                expected[num_expected++] =
                                    FMT_EXPECT_DECIMAL64_PTR;
                            else if (mod == 11)
                                expected[num_expected++] =
                                    FMT_EXPECT_DECIMAL128_PTR;
                            else
                                expected[num_expected++] = FMT_EXPECT_FLOAT_PTR;
                            break;
                        case 's':
                        case 'c':
                            expected[num_expected++] = FMT_EXPECT_STRING;
                            break;
                        case 'p':
                            expected[num_expected++] = FMT_EXPECT_POINTER;
                            break;
                        case 'n':
                            // mirror the printf-side %n arm above (and
                            // the scanf runtime's store_int(), already
                            // modifier-aware). Sign-agnostic 8-byte target for
                            // the wide modifiers, same as gcc/clang -Wformat.
                            if (mod == 1)
                                expected[num_expected++] = FMT_EXPECT_SCHAR_PTR;
                            else if (mod == 2)
                                expected[num_expected++] = FMT_EXPECT_SHORT_PTR;
                            else if (mod == 3 || mod == 4 || mod == 5 ||
                                     mod == 6 || mod == 7 || mod == 8)
                                expected[num_expected++] =
                                    FMT_EXPECT_LONG_PTR_ANYSIGN;
                            else
                                expected[num_expected++] = FMT_EXPECT_INT_PTR;
                            break;
                        default:
                            expected[num_expected++] = FMT_EXPECT_INT_PTR;
                            break;
                    }
                }
                fmt_count++;
                p++;
            }
            if (suppressed) {
                num_expected = expected_before;
                fmt_count    = count_before;
            }
        } else {
            p++;
        }
    }

    // Count remaining specifiers beyond MAX_FMT_ARGS
    while (*p) {
        if (*p == '%') {
            p++;
            if (*p == '%') {
                p++;
                continue;
            }
            p = skip_format_flags(p);
            if (*p == '*') {
                fmt_count++;
                p++;
            }
            while (*p >= '0' && *p <= '9')
                p++;
            if (*p == '.') {
                p++;
                if (*p == '*') {
                    fmt_count++;
                    p++;
                } else
                    while (*p >= '0' && *p <= '9')
                        p++;
            }
            while (*p == 'h' || *p == 'l' || *p == 'L' || *p == 'z' ||
                   *p == 'j' || *p == 't' || *p == 'H' || *p == 'D')
                p++;
            if (*p) {
                fmt_count++;
                p++;
            }
        } else {
            p++;
        }
    }

    // Check arg count
    if (fmt_count != num_varargs) {
        if (fmt_count < num_varargs)
            warn_tok(vm, tok, CCCC_WARN_FORMAT,
                     "too many arguments for format string "
                     "(format expects %d, call provides %d)",
                     fmt_count, num_varargs);
        else
            warn_tok(vm, tok, CCCC_WARN_FORMAT,
                     "too few arguments for format string "
                     "(format expects %d, call provides %d)",
                     fmt_count, num_varargs);
        return;
    }

    // Type-check each variadic argument
    int check_idx = 0;
    vararg        = args;
    vararg_idx    = 0;
    while (vararg && check_idx < num_expected) {
        vararg_idx++;
        if (vararg_idx >= type_attrs(func_ty)->format_fmt_first_arg) {
            int   exp    = expected[check_idx];
            Type *arg_ty = vararg->ty;
            if (arg_ty->kind == TY_ARRAY || arg_ty->kind == TY_VLA)
                arg_ty = pointer_to(vm, arg_ty->base);
            bool ok = true;
            switch (exp) {
                case FMT_EXPECT_INT:
                case FMT_EXPECT_UINT: // either sign, as clang and gcc
                    ok = arg_ty->kind == TY_INT || arg_ty->kind == TY_CHAR ||
                         arg_ty->kind == TY_SHORT || arg_ty->kind == TY_LONG ||
                         arg_ty->kind == TY_BOOL || arg_ty->kind == TY_ENUM;
                    break;
                case FMT_EXPECT_DOUBLE:
                    // a `long double` handed to a plain %f/%e/%g is a
                    // width mismatch, not a promotion -- CCCC now marshals a
                    // variadic `long double` as a real ffi_type_longdouble,
                    // so passing one where the conversion reads a `double`
                    // desyncs the argument frame (gcc/clang -Wformat flag it
                    // too). TY_FLOAT is genuinely promoted to double and
                    // stays accepted.
                    ok =
                        (arg_ty->kind == TY_DOUBLE || arg_ty->kind == TY_FLOAT);
                    break;
                case FMT_EXPECT_STRING:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_CHAR);
                    break;
                case FMT_EXPECT_POINTER:
                    ok = (arg_ty->kind == TY_PTR);
                    break;
                case FMT_EXPECT_INT_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          (arg_ty->base->kind == TY_INT ||
                           arg_ty->base->kind == TY_CHAR ||
                           arg_ty->base->kind == TY_SHORT ||
                           arg_ty->base->kind == TY_LONG));
                    break;
                case FMT_EXPECT_UINT_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->is_unsigned &&
                          (arg_ty->base->kind == TY_INT ||
                           arg_ty->base->kind == TY_CHAR ||
                           arg_ty->base->kind == TY_SHORT ||
                           arg_ty->base->kind == TY_LONG));
                    break;
                case FMT_EXPECT_FLOAT_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          (arg_ty->base->kind == TY_FLOAT ||
                           arg_ty->base->kind == TY_DOUBLE ||
                           arg_ty->base->kind == TY_LDOUBLE));
                    break;
                case FMT_EXPECT_LONG:
                case FMT_EXPECT_ULONG:
                    ok = (arg_ty->kind == TY_LONG);
                    break;
                case FMT_EXPECT_LDOUBLE:
                    ok = (arg_ty->kind == TY_LDOUBLE);
                    break;
                case FMT_EXPECT_LONG_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_LONG &&
                          !arg_ty->base->is_unsigned);
                    break;
                case FMT_EXPECT_ULONG_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_LONG &&
                          arg_ty->base->is_unsigned);
                    break;
                case FMT_EXPECT_LONG_PTR_ANYSIGN:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_LONG);
                    break;
                case FMT_EXPECT_SHORT_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_SHORT);
                    break;
                case FMT_EXPECT_SCHAR_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_CHAR);
                    break;
                case FMT_EXPECT_LDOUBLE_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_LDOUBLE);
                    break;
                case FMT_EXPECT_DECIMAL32:
                    ok = (arg_ty->kind == TY_DECIMAL32);
                    break;
                case FMT_EXPECT_DECIMAL64:
                    ok = (arg_ty->kind == TY_DECIMAL64);
                    break;
                case FMT_EXPECT_DECIMAL128:
                    ok = (arg_ty->kind == TY_DECIMAL128);
                    break;
                case FMT_EXPECT_DECIMAL32_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_DECIMAL32);
                    break;
                case FMT_EXPECT_DECIMAL64_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_DECIMAL64);
                    break;
                case FMT_EXPECT_DECIMAL128_PTR:
                    ok = (arg_ty->kind == TY_PTR && arg_ty->base &&
                          arg_ty->base->kind == TY_DECIMAL128);
                    break;
            }
            if (!ok)
                warn_tok(vm, tok, CCCC_WARN_FORMAT,
                         "format argument %d expected type '%s' "
                         "but argument has incompatible type",
                         check_idx + 1, fmt_type_names[exp]);
            check_idx++;
        }
        vararg = vararg->next;
    }
}

// The call checker: the parser's funcall(), the AST builder's MakeFuncCall and
// the Quote() splice recheck all convert and validate a call through it.

Type *call_fn_type(Node *fn) {
    if (fn->ty->kind == TY_FUNC)
        return fn->ty;
    if (fn->ty->kind == TY_PTR && fn->ty->base->kind == TY_FUNC)
        return fn->ty->base;
    return NULL;
}

void call_check_begin(CallCheck *cc, Type *fn_ty) {
    *cc = (CallCheck){.fn_ty = fn_ty, .param_ty = fn_ty->params, .index = 1};
}

static bool matches_union_member(Node *arg, Type *want) {
    Type *have = arg->ty;
    if (have->kind == TY_ARRAY || have->kind == TY_VLA)
        have = have->base;
    else if (have->kind != TY_FUNC)
        return is_compatible(have, want) ||
               (want->kind == TY_PTR &&
                (have->kind == TY_NULLPTR_T ||
                 (arg->kind == ND_NUM && is_integer(have) && !arg->val) ||
                 (have->kind == TY_PTR &&
                  (want->base->kind == TY_VOID ||
                   have->base->kind == TY_VOID ||
                   is_compatible(have->base, want->base)))));
    return want->kind == TY_PTR && (want->base->kind == TY_VOID ||
                                    is_compatible(have, want->base));
}

// An argument of a member's type, as the transparent union holding it.
static Node *wrap_union_argument(VirtualMachine *vm, Node *arg, Type *ty,
                                 Token *tok) {
    for (Member *m = type_agg(ty)->members; m; m = m->next) {
        if (!matches_union_member(arg, m->ty))
            continue;
        if (!vm->compiler.current_fn)
            error_tok(vm, tok,
                      "a transparent union argument is only converted inside a "
                      "function");
        Obj  *var     = new_lvar(vm, "", 0, ty);
        Node *member  = new_unary(vm, ND_MEMBER, new_var_node(vm, var, tok), tok);
        member->member = m;
        Node *set = new_binary(vm, ND_ASSIGN, member, new_cast(vm, arg, m->ty),
                               tok);
        Node *use = new_binary(vm, ND_COMMA, set, new_var_node(vm, var, tok),
                               tok);
        add_type(vm, use);
        return use;
    }
    return arg;
}

// Checks one argument against the next parameter and returns it converted to
// that parameter's type, or NULL to drop it (too many arguments under error
// recovery). From a $@k splice placeholder on, checking is deferred until the
// splice is expanded.
Node *call_check_arg(VirtualMachine *vm, CallCheck *cc, Node *arg, Token *tok) {
    if (!cc->deferred && arg->kind == ND_VAR && arg->var &&
        arg->var->is_splice_placeholder)
        cc->deferred = true;
    if (cc->deferred)
        return arg;

    Type *param_ty = cc->param_ty;
    if (!param_ty && !cc->fn_ty->is_variadic) {
        if (vm->collect_errors &&
            error_tok_recover(vm, tok, "too many arguments")) {
            return NULL;
        }
        error_tok(vm, tok, "too many arguments");
    }

    if (param_ty) {
        // [static N] minimum-size check: only enforceable when the
        // argument is a compile-time-sized array; bare pointers are
        // best-effort.
        if (type_arr(param_ty)->static_min > 0 && arg->ty->kind == TY_ARRAY &&
            arg->ty->array_len >= 0 &&
            arg->ty->array_len < type_arr(param_ty)->static_min) {
            warn_tok(vm, tok, CCCC_WARN_STATIC_ARRAY_SIZE,
                     "array argument has %d element%s but parameter "
                     "requires at least %d",
                     arg->ty->array_len, arg->ty->array_len == 1 ? "" : "s",
                     type_arr(param_ty)->static_min);
        }

        if (param_ty->is_transparent_union)
            cc_reject_dependent(vm, arg);

        if (param_ty->is_transparent_union &&
            !aggregate_compatible(vm, arg, param_ty))
            arg = wrap_union_argument(vm, arg, param_ty, tok);

        if (is_dependent(arg->ty)) {
            arg = cc_defer_conversion(vm, arg, param_ty, AGGR_ARG, cc->index);
        } else if (!aggregate_compatible(vm, arg, param_ty)) {
            if (!vm->collect_errors ||
                !error_tok_recover(vm, tok, "incompatible type for argument %d",
                                   cc->index))
                error_tok(vm, tok, "incompatible type for argument %d",
                          cc->index);
        } else if (param_ty->kind != TY_STRUCT && param_ty->kind != TY_UNION &&
                   !param_ty->is_vector) {
            warn_implicit_conversion(vm, arg, param_ty, tok);
            arg = new_cast(vm, arg, param_ty);
        }
        cc->param_ty = param_ty->next;
        cc->index++;
    } else {
        // If parameter type is omitted (e.g. in "..."), float
        // arguments are promoted to double.
        if (is_dependent(arg->ty)) {
            arg      = new_cast(vm, arg, ty_comptime);
            arg->val = CC_OPEN_PROMOTE;
        } else if (arg->ty->kind == TY_FLOAT)
            arg = new_cast(vm, arg, ty_double);
    }
    return arg;
}

// Reports the first parameter a call leaves without an argument. Under error
// recovery, appends placeholder arguments after `tail` instead of exiting.
void call_check_end(VirtualMachine *vm, CallCheck *cc, Token *tok, Node *tail) {
    Type *param_ty = cc->param_ty;
    if (cc->deferred || !param_ty)
        return;
    const char *missing = "too few arguments";
    if (param_ty->param_name)
        missing = arena_format(
            vm, "too few arguments: no argument for parameter '%.*s'",
            param_ty->param_name->len, param_ty->param_name->loc);
    if (!vm->collect_errors || !error_tok_recover(vm, tok, "%s", missing))
        error_tok(vm, tok, "%s", missing);
    for (; param_ty; param_ty = param_ty->next) {
        Node *placeholder = new_node(vm, ND_NUM, tok);
        placeholder->ty   = param_ty;
        placeholder->val  = 0;
        tail = tail->next = placeholder;
    }
}

// Runs call_validate now, or from cc_retype when an argument has not expanded.
void cc_validate_call(VirtualMachine *vm, Node *call) {
    for (Node *a = call->args; a; a = a->next)
        if (is_dependent(a->ty) || cc_expr_contains_macro_call(a)) {
            call->validate_after_expansion = true;
            return;
        }
    call_validate(vm, call->lhs, call->func_ty, call->args, call->tok);
}

// Whether `arg`, before any cast, is the address of a pointer.
static bool leads_to_pointer(Node *arg) {
    while (arg->kind == ND_CAST)
        arg = arg->lhs;
    return arg->ty && arg->ty->base && arg->ty->base->kind == TY_PTR;
}

// Validates a call whose arguments are final: -Wformat, nonnull, sentinel,
// sizeof-pointer memaccess and `_Float16` through `...`.
void call_validate(VirtualMachine *vm, Node *fn, Type *ty, Node *args,
                   Token *tok) {
    if (vm->compiler.warnings & CCCC_WARN_FORMAT)
        validate_format_call(vm, tok, ty, args);

    // __attribute__((nonnull)): warn on statically-provable-null arguments.
    if (vm->compiler.dead_code_depth == 0 &&
        (vm->compiler.warnings & CCCC_WARN_NONNULL))
        validate_nonnull_call(vm, ty, args);

    // __attribute__((sentinel)): warn on a missing/non-literal NULL terminator.
    if (vm->compiler.dead_code_depth == 0 &&
        (vm->compiler.warnings & CCCC_WARN_SENTINEL))
        validate_sentinel_call(vm, tok, ty, args);

    if ((vm->compiler.warnings & CCCC_WARN_SIZEOF_POINTER_MEMACCESS) &&
        fn->kind == ND_VAR && fn->var && fn->var->name) {
        const char *fname = fn->var->name;
        if (strcmp(fname, "memset") == 0 || strcmp(fname, "memcpy") == 0 ||
            strcmp(fname, "memmove") == 0 || strcmp(fname, "memcmp") == 0) {
            Node *a = args;
            for (int i = 0; a && i < 2; i++)
                a = a->next;
            // strip any implicit cast to the parameter type to reach the sizeof
            // node
            Node *inner = a;
            while (inner && inner->kind == ND_CAST)
                inner = inner->lhs;
            if (inner && inner->is_sizeof_ptr_expr &&
                !leads_to_pointer(args) && !leads_to_pointer(args->next))
                warn_tok(vm, fn->tok, CCCC_WARN_SIZEOF_POINTER_MEMACCESS,
                         "argument to '%s' is the size of a pointer; "
                         "use sizeof(*ptr) or sizeof(pointed-to type) instead",
                         fname);
        }
    }

    if (ty->is_variadic || ty->is_unprototyped) {
        int fixed = 0;
        for (Type *p = ty->params; p; p = p->next)
            fixed++;
        int i = 0;
        for (Node *a = args; a; a = a->next, i++)
            if (i >= fixed && a->ty && is_float16(a->ty))
                error_tok(vm, a->tok,
                          "a _Float16 argument cannot be passed through '...'; "
                          "convert it to double");
    }
}

// Builds the ND_FUNCALL for checked arguments. A parser call also gets the
// caller-side buffer a struct return needs; a builder call runs where no
// function is current, so it relies on the VM's return-buffer pool instead.
Node *call_finish(VirtualMachine *vm, Node *fn, Type *ty, Node *args,
                  Token *tok, bool deferred, bool ret_buffer) {
    // __attribute__((error("msg"))): emit a compile-time error on every live
    // call. Suppressed when dead_code_depth > 0, i.e. the call site is inside a
    // statically-dead branch identified by static_branch_value() at the
    // enclosing if-statement.  Under collect_errors recovery a live error_tok
    // may longjmp past the decrement — but dead branches never trigger
    // error_tok, so the counter stays balanced.
    if (type_attrs(ty)->attr_error_msg && vm->compiler.dead_code_depth == 0)
        error_tok(vm, fn->tok, "%s", type_attrs(ty)->attr_error_msg);

    // __attribute__((warning("msg"))): emit a compile-time warning on every
    // live call.
    if (type_attrs(ty)->attr_warning_msg && vm->compiler.dead_code_depth == 0)
        warn_tok(vm, fn->tok, CCCC_WARN_ATTRIBUTES, "%s",
                 type_attrs(ty)->attr_warning_msg);

    for (Node *a = args; a && !deferred; a = a->next) {
        add_type(vm, a);
        require_complete_value(vm, a);
    }

    Node *node           = new_unary(vm, ND_FUNCALL, fn, tok);
    node->func_ty        = ty;
    node->ty             = unqualified(vm, ty->return_ty);
    node->args           = args;
    node->has_splice_arg = deferred;
    require_complete_value(vm, node);
    if (!deferred)
        cc_validate_call(vm, node);

    // If a function returns a struct, it is caller's responsibility
    // to allocate a space for the return value.
    if (ret_buffer &&
        (node->ty->kind == TY_STRUCT || node->ty->kind == TY_UNION)) {
        node_misc_mut(vm, node)->ret_buffer = new_lvar(vm, "", 0, node->ty);
        node_misc(node)->ret_buffer->is_ret_buffer = true;
    }
    return node;
}

Node *cc_new_macro_call(VirtualMachine *vm, MacroFn *pm, Token *tok, Node *args,
                        int arg_count) {
    Node *node                               = new_node(vm, ND_MACRO_CALL, tok);
    node_misc_mut(vm, node)->macro_name      = pm->name;
    node->args                               = args;
    node_misc_mut(vm, node)->macro_arg_count = arg_count;
    node_misc_mut(vm, node)->macro_scope     = vm->compiler.scope;
    node->ty = ty_comptime;
    return node;
}

// funcall = (assign ("," assign)*)? ")"
// `recv` is a method's receiver, which comes before the written arguments.
static Node *funcall(VirtualMachine *vm, Token **rest, Token *tok, Node *fn,
                     Node *recv) {
    add_type(vm, fn);

    cc_reject_dependent(vm, fn);
    Type *ty = call_fn_type(fn);
    if (!ty)
        error_tok(vm, fn->tok, "not a function");

    CallCheck cc;
    call_check_begin(&cc, ty);

    Node      head       = {};
    Node     *cur        = &head;
    KeyedArg *keyed      = NULL;
    bool      parsed_arg = false;

    if (recv) {
        add_type(vm, recv);
        cur = cur->next = call_check_arg(vm, &cc, recv, recv->tok);
    }
    while (!equal(tok, ")")) {
        if (parsed_arg)
            tok = skip(vm, tok, ",");
        parsed_arg = true;

        if (cc_keyed_arg(vm, &tok, tok, &keyed))
            continue;
        Node *arg  = assign(vm, &tok, tok);
        add_type(vm, arg);

        arg = call_check_arg(vm, &cc, arg, tok);
        if (!arg)
            continue;
        cur = cur->next = arg;
    }

    Node *prelude = NULL;
    if (keyed || cc.param_ty)
        prelude = cc_fill_arguments(vm, &cc, &head, &cur, keyed,
                                    fn->kind == ND_VAR && fn->var &&
                                        fn->var->is_function,
                                    tok);
    call_check_end(vm, &cc, tok, cur);
    Node *node = call_finish(vm, fn, ty, head.next, tok, cc.deferred, true);
    if (prelude) {
        node               = new_binary(vm, ND_COMMA, prelude, node, tok);
        node->call_prelude = true;
        add_type(vm, node);
    }
    *rest = skip(vm, tok, ")");
    return node;
}

// whether two _Generic association type-names collide under C23
// 6.7.11p2 ("no two ... shall specify compatible types"). Two caveats over
// a bare is_compatible():
//  - is_compatible() is deliberately lax about qualifiers -- it treats
//    `char *` and `const char *` as compatible, which is right for its own
//    callers but would wrongly reject the const-correct <string.h>
//    dispatch macros. The C notion of compatible types keeps qualifiers,
//    so require them to agree at the top level and down every matched
//    pointer level.
static bool assoc_types_collide(Type *a, Type *b) {
    if (!a || !b)
        return false;
    if (a->is_const != b->is_const || a->is_volatile != b->is_volatile ||
        a->is_restrict != b->is_restrict || a->is_atomic != b->is_atomic)
        return false;
    if (a->kind == TY_PTR && b->kind == TY_PTR)
        return assoc_types_collide(a->base, b->base);
    // Both gcc and clang accept `_Atomic int:` next to `int:` and pick the
    // plain arm.
    return is_compatible_ignoring_atomic(a, b);
}

// generic-selection = "(" assign "," generic-assoc ("," generic-assoc)* ")"
//
// generic-assoc = type-name ":" assign
//               | "default" ":" assign
static Node *generic_selection(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = skip(vm, tok, "(");

    vm->compiler.unevaluated++;
    Node *ctrl = assign(vm, &tok, tok);
    add_type(vm, ctrl);
    vm->compiler.unevaluated--;
    cc_reject_dependent(vm, ctrl);

    Type *t1 = ctrl->ty;
    if (t1->kind == TY_FUNC)
        t1 = pointer_to(vm, t1);
    else if (t1->kind == TY_ARRAY && !t1->is_vector)
        t1 = pointer_to(vm, t1->base);
    t1              = copy_type(vm, t1);
    t1->is_const    = false;
    t1->is_volatile = false;
    t1->is_restrict = false;
    clear_atomic(t1);
    // These strips are the lvalue conversion of the controlling expression
    // (C23 6.7.11p3): the top-level cvr qualifiers AND `_Atomic` are dropped
    // before any arm is matched. Since the arm match compares
    // qualifiers, so an association naming a top-level-qualified type
    // (`const int:`, `_Atomic int:`) can now never be selected by an
    // unqualified controlling expression -- matching gcc/clang, both of
    // which pick a plain `int:` arm for an `_Atomic int` lvalue. (gcc also
    // strips `_Atomic` from a non-lvalue cast like `(_Atomic int)0`; clang
    // keeps it there. CCCC has no general lvalue predicate and that cast
    // shape is pathological -- strip unconditionally, i.e. follow gcc; see
    // docs/types.md and.) origin is deliberately kept: it is the only link
    // back to the original Type*, so an association naming a tagged type
    // (`struct S`, `enum G`) still matches its own controlling expression by
    // identity.

    Node *match        = NULL;
    Node *default_node = NULL;

    // C23 6.7.11p2 -- a generic selection has at most one `default`
    // association, and no two associations may specify mutually compatible
    // types. gcc and clang both hard-error on a violation; track the
    // associations seen so far (Level 1 has no parser recovery, so a single
    // error_tok at the offending arm is the whole diagnostic).
    bool seen_default = false;
    struct AssocSeen {
        Type             *ty;
        struct AssocSeen *next;
    } *seen = NULL;

    while (!consume(vm, rest, tok, ")")) {
        tok = skip(vm, tok, ",");

        if (equal(tok, "default")) {
            Token *kw = tok;
            tok       = skip(vm, tok->next, ":");
            if (seen_default)
                error_tok(vm, kw, "duplicate 'default' case in '_Generic'");
            seen_default = true;
            Node *node   = assign(vm, &tok, tok);
            if (!default_node)
                default_node = node;
            continue;
        }

        // inside an association the next `:` is always the
        // association colon -- a C23 `enum E : T` underlying type may not
        // be spelled here (matching gcc/clang). enum_specifier() consults
        // this flag; save/restore so nested _Generic composes.
        Token *ty_tok                 = tok;
        bool   saved_ga               = vm->compiler.in_generic_assoc;
        vm->compiler.in_generic_assoc = true;
        Type *t2                      = typename(vm, &tok, tok);
        vm->compiler.in_generic_assoc = saved_ga;

        for (struct AssocSeen *s = seen; s; s = s->next)
            if (assoc_types_collide(s->ty, t2))
                error_tok(vm, ty_tok,
                          "'_Generic' specifies two compatible types");
        struct AssocSeen *entry =
            arena_alloc(&vm->compiler.parser_arena, sizeof(struct AssocSeen));
        entry->ty   = t2;
        entry->next = seen;
        seen        = entry;

        tok         = skip(vm, tok, ":");
        Node *node  = assign(vm, &tok, tok);
        if (!match && is_compatible_qualified_strict(t1, t2))
            match = node;
    }

    Node *ret = match ? match : default_node;
    if (!ret)
        error_tok(vm, start,
                  "controlling expression type not compatible with"
                  " any generic association type");
    return ret;
}

// primary = "(" "{" stmt+ "}" ")"
//         | "(" expr ")"
//         | "sizeof" "(" type-name ")"
//         | "sizeof" unary
//         | "_Alignof" "(" type-name ")"
//         | "_Alignof" unary
//         | "_Generic" generic-selection
//         | "__builtin_types_compatible_p" "(" type-name, type-name, ")"
//         | ident
//         | str
//         | num
// A constant memory-order argument as order + 1; 0 (seq_cst) when it is
// computed or out of range.
static uint8_t atomic_order(VirtualMachine *vm, Node *n) {
    add_type(vm, n);
    if (!is_const_expr(vm, n))
        return 0;
    int64_t order = eval(vm, n);
    return order >= 0 && order <= 5 ? order + 1 : 0;
}

static uint8_t atomic_order_arg(VirtualMachine *vm, Token **rest, Token *tok) {
    return atomic_order(vm, assign(vm, rest, tok));
}

static bool atomic_weak_arg(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *n = assign(vm, rest, tok);
    add_type(vm, n);
    return is_const_expr(vm, n) && eval(vm, n) != 0;
}

// The load half of a read-modify-write order: what a CAS failure and the
// initial load of a retry loop may use.
static uint8_t atomic_load_order(uint8_t mo) {
    return mo == 5   ? 3
           : mo == 4 ? 1
                     : mo; // acq_rel -> acquire, release -> relaxed
}

// `*ptr` for a value argument of a generic __atomic_* builtin on `obj`.
static Node *atomic_generic_value(VirtualMachine *vm, Node *obj, Node *ptr) {
    add_type(vm, obj);
    add_type(vm, ptr);
    cc_reject_dependent(vm, obj);
    cc_reject_dependent(vm, ptr);
    if (obj->ty->kind != TY_PTR)
        error_tok(vm, obj->tok, "pointer expected");
    if (ptr->ty->kind != TY_PTR)
        error_tok(vm, ptr->tok, "pointer expected");
    if (obj->ty->base->kind == TY_VOID ||
        !is_compatible(unqualified(vm, obj->ty->base),
                       unqualified(vm, ptr->ty->base)))
        error_tok(vm, ptr->tok,
                  "this pointer and the atomic object's point to different "
                  "types");
    return new_unary(vm, ND_DEREF, ptr, ptr->tok);
}

// The generic builtins, whose values are passed by address, in terms of the
// `_n` nodes: `__atomic_exchange(p, v, r, mo)` is `*r = exchange_n(p, *v, mo)`.
// NULL when `tok` is none of them.
static Node *atomic_generic(VirtualMachine *vm, Token **rest, Token *tok) {
    NodeKind kind = equal(tok, "__atomic_load")       ? ND_ALOAD
                    : equal(tok, "__atomic_store")    ? ND_ASTORE
                    : equal(tok, "__atomic_exchange") ? ND_EXCH
                    : equal(tok, "__atomic_compare_exchange") ? ND_CAS
                                                              : ND_NULL_EXPR;
    if (kind == ND_NULL_EXPR)
        return NULL;
    Node *node = new_node(vm, kind, tok), *arg[3] = {0};
    int   nargs = kind == ND_ALOAD || kind == ND_ASTORE ? 2 : 3;
    tok         = skip(vm, tok->next, "(");
    for (int i = 0; i < nargs; i++) {
        arg[i] = assign(vm, &tok, tok);
        add_type(vm, arg[i]);
        if (arg[i]->ty->kind == TY_ARRAY)
            arg[i] = new_cast(vm, arg[i], pointer_to(vm, arg[i]->ty->base));
        tok = skip(vm, tok, ",");
    }
    if (kind == ND_CAS) {
        atomic_generic_value(vm, arg[0], arg[1]);
        node->atomic_weak = atomic_weak_arg(vm, &tok, tok);
        tok               = skip(vm, tok, ",");
        node->atomic_mo   = atomic_order_arg(vm, &tok, tok);
        tok               = skip(vm, tok, ",");
        node->atomic_mo_fail             = atomic_order_arg(vm, &tok, tok);
        node_atom_mut(vm, node)->cas_addr = arg[0];
        node_atom_mut(vm, node)->cas_old  = arg[1];
        node_atom_mut(vm, node)->cas_new =
            atomic_generic_value(vm, arg[0], arg[2]);
        *rest = skip(vm, tok, ")");
        return node;
    }
    node->atomic_mo = atomic_order_arg(vm, &tok, tok);
    *rest           = skip(vm, tok, ")");
    node->lhs       = arg[0];
    if (kind != ND_ALOAD)
        node->rhs = atomic_generic_value(vm, arg[0], arg[1]);
    if (kind != ND_ASTORE)
        node = new_binary(vm, ND_ASSIGN,
                          atomic_generic_value(vm, arg[0], arg[nargs - 1]),
                          atomic_result(vm, node), node->tok);
    return new_cast(vm, node, ty_void);
}

// shared CAS-retry-loop desugar for the __atomic_fetch_* builtin
// family (primary()'s "__atomic_fetch_{add,sub,and,or,xor}" arm below). Same
// shape as to_assign()'s `_Atomic x op= y` desugar (src/core/parse_expr.c),
// minus that desugar's lvalue handling -- `obj` is a plain pointer expression.
//
//   ({ T *addr = (obj); T val = (valexpr); T old = atomic_load(addr); T new;
//      do { new = old op_kind val; }
//      while (!__atomic_compare_exchange_n(addr, &old, new, ...));
//      old;
//   })
//
// obj/val are hoisted into fresh locals *before* the loop so a CAS retry
// never re-evaluates them (single evaluation, e.g.
// __atomic_fetch_add(ptr, f(), order) must call f() exactly once) -- the
// same invariant include/stdatomic.h's __cccc_atomic_fetch_op documents.
static Node *build_atomic_fetch_op(VirtualMachine *vm, Token *tok, Node *obj,
                                   Node *valexpr, NodeKind op_kind, bool scaled,
                                   uint8_t mo) {
    add_type(vm, obj);
    if (!obj->ty || obj->ty->kind != TY_PTR)
        error_tok(vm, tok, "atomic builtin: first argument must be a pointer");
    // A typedef spelling such as atomic_char would keep _Atomic on the
    // temporaries.
    Type *pointee   = copy_type(vm, unqualified(vm, obj->ty->base));
    pointee->origin = NULL;
    bool  is_ptr    = pointee->kind == TY_PTR;
    bool  add_sub   = op_kind == ND_ADD || op_kind == ND_SUB;
    if (!is_ptr && !is_integer(pointee) && !(add_sub && is_flonum(pointee)))
        error_tok(vm, tok, "atomic fetch-and-%s on an unsupported type",
                  op_kind == ND_ADD      ? "add"
                  : op_kind == ND_SUB    ? "sub"
                  : op_kind == ND_BITAND ? "and"
                  : op_kind == ND_BITOR  ? "or"
                                         : "xor");
    Type *val_ty    = is_ptr ? ty_long : pointee;

    Node  head    = {};
    Node *cur     = &head;

    Obj  *addr    = new_lvar(vm, "", 0, obj->ty);
    Obj  *val       = new_lvar(vm, "", 0, val_ty);
    Obj  *old     = new_lvar(vm, "", 0, pointee);
    Obj  *newv    = new_lvar(vm, "", 0, pointee);

    cur = cur->next = new_unary(
        vm, ND_EXPR_STMT,
        new_binary(vm, ND_ASSIGN, new_var_node(vm, addr, tok), obj, tok), tok);
    cur = cur->next = new_unary(
        vm, ND_EXPR_STMT,
        new_binary(vm, ND_ASSIGN, new_var_node(vm, val, tok), valexpr, tok),
        tok);
    // The first read must itself be atomic: a plain read races with another
    // thread's CAS.
    Node *first_load      = new_node(vm, ND_ALOAD, tok);
    first_load->lhs       = new_var_node(vm, addr, tok);
    first_load->atomic_mo = atomic_load_order(mo);
    node_chk_mut(vm, first_load->lhs)->rmw_lvalue = addressed_lvalue(obj);
    cur = cur->next = new_unary(
        vm, ND_EXPR_STMT,
        new_binary(vm, ND_ASSIGN, new_var_node(vm, old, tok), first_load, tok),
        tok);

    Node *loop       = new_node(vm, ND_DO, tok);
    node_ctl_mut(vm, loop)->brk_label  = new_unique_name(vm);
    node_ctl_mut(vm, loop)->cont_label = new_unique_name(vm);

    Node *oldv       = new_var_node(vm, old, tok);
    Node *valv       = new_var_node(vm, val, tok);
    Node *combined;
    if (is_ptr && (op_kind == ND_ADD || op_kind == ND_SUB)) {
        // C11 scales by the pointee; GCC's builtins move bytes.
        Node *base =
            scaled ? oldv : new_cast(vm, oldv, pointer_to(vm, ty_char));
        combined = op_kind == ND_ADD ? new_add(vm, base, valv, tok)
                                     : new_sub(vm, base, valv, tok);
        combined = new_cast(vm, combined, pointee);
    } else if (is_ptr) {
        // and/or/xor on the pointer's integer value.
        Node *oldi = new_cast(vm, oldv, ty_long);
        combined   = new_binary(vm, op_kind, oldi, valv, tok);
        combined   = new_cast(vm, combined, pointee);
    } else {
        combined = new_binary(vm, op_kind, oldv, valv, tok);
    }
    Node *body =
        new_binary(vm, ND_ASSIGN, new_var_node(vm, newv, tok), combined, tok);
    node_ctl_mut(vm, loop)->then     = new_node(vm, ND_BLOCK, tok);
    node_ctl(loop)->then->body       = new_unary(vm, ND_EXPR_STMT, body, tok);

    Node *cas        = new_node(vm, ND_CAS, tok);
    node_atom_mut(vm, cas)->cas_addr = new_var_node(vm, addr, tok);
    node_atom_mut(vm, cas)->cas_old =
        new_unary(vm, ND_ADDR, new_var_node(vm, old, tok), tok);
    node_atom_mut(vm, cas)->cas_new = new_var_node(vm, newv, tok);
    cas->atomic_mo      = mo;
    cas->atomic_mo_fail = atomic_load_order(mo);
    node_ctl_mut(vm, loop)->cond    = new_unary(vm, ND_NOT, cas, tok);

    cur = cur->next = loop;
    cur             = cur->next =
        new_unary(vm, ND_EXPR_STMT, new_var_node(vm, old, tok), tok);

    Node *node = new_node(vm, ND_STMT_EXPR, tok);
    node->body = head.next;
    // The serializer reads the first two statements back: the address and
    // value hoists.
    node->atomic_fetch_op     = op_kind;
    node->atomic_fetch_old    = true;
    node->atomic_fetch_scaled = scaled;
    node->atomic_mo           = mo;
    return node;
}

// A statement expression whose block declares cleanup vars keeps that block,
// so its cleanups run, and takes its value from a temporary assigned inside it:
// `({ s; e; })` becomes `({ { s; tmp = e; } tmp; })`, which copies the value
// before the cleanups run, as gcc does. A value whose type a comptime call
// decides waits for cc_retype().
Node *cc_stmt_expr_body(VirtualMachine *vm, Node *blk) {
    Node *last = blk->body;
    while (last && last->next)
        last = last->next;
    if (!node_ctl(blk)->cleanup_vars || !last || last->kind != ND_EXPR_STMT)
        return blk->body;

    add_type(vm, last->lhs);
    Type *ty = last->lhs->ty;
    Node *value;
    if (is_dependent(ty))
        return blk;
    if (ty->kind == TY_VOID) {
        value = new_cast(vm, new_num(vm, 0, last->tok), ty_void);
    } else {
        if (ty->kind == TY_ARRAY && !ty->is_vector)
            ty = pointer_to(vm, ty->base);
        else if (ty->kind == TY_FUNC)
            ty = pointer_to(vm, ty);
        Obj *tmp  = new_lvar(vm, "", 0, ty);
        last->lhs = new_binary(vm, ND_ASSIGN, new_var_node(vm, tmp, last->tok),
                               new_cast(vm, last->lhs, ty), last->tok);
        value     = new_var_node(vm, tmp, last->tok);
    }
    blk->next = new_unary(vm, ND_EXPR_STMT, value, last->tok);
    return blk;
}

// `T.name(args)`: a call of T's method with the arguments as written. NULL when
// tok names no struct or union.
static Node *type_method_call(VirtualMachine *vm, Token **rest, Token *tok) {
    bool   tagged = !equal(tok->next, ".");
    Type  *ty     = tagged ? find_tag(vm, tok->next) : find_typedef(vm, tok);
    Token *name   = tagged ? tok->next->next->next : tok->next->next;
    if (!ty || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        return NULL;
    MemberHook *hook = cc_find_member_hook(vm, ty, name);
    if (!hook || !hook->is_method)
        error_tok(vm, name, "the type has no method '%.*s'", name->len,
                  name->loc);
    if (!equal(name->next, "("))
        error_tok(vm, name,
                  "'%.*s' is a method; call it, or name the function '%s'",
                  name->len, name->loc, obj_display_name(hook->fn));
    return funcall(vm, rest, name->next->next, object_ref(vm, hook->fn, name),
                   NULL);
}

// `T(...)`, where `tok` names the type: a call of T's @ctor function, or the
// literal `(T){...}`.
static Node *construction(VirtualMachine *vm, Token **rest, Token *tok,
                          Type *ty) {
    Obj *ctor = cc_begin_construction(vm, tok, ty);
    if (ctor)
        return funcall(vm, rest, tok->next->next, object_ref(vm, ctor, tok),
                       NULL);
    VarAttr attr = {};
    return literal_object(vm, rest, tok->next, ty, &attr, tok);
}

// The number in the argument of __builtin_nan, cut to 64 bits: decimal, 0 octal,
// 0b binary or 0x hexadecimal. False if it is anything else.
static bool nan_number(Token *arg, uint64_t *number) {
    *number = 0;
    while (equal(arg, "("))
        arg = arg->next;
    if (arg->kind != TK_STR || tok_lit(arg)->ty->base->size != 1 ||
        !equal(arg->next, ")"))
        return false;
    const char *p = tok_lit(arg)->str;
    int         n = tok_lit(arg)->ty->array_len - 1, base = 10;
    if (n > 1 && *p == '0') {
        char c = p[1] | 0x20;
        base   = c == 'x' ? 16 : c == 'b' ? 2 : 8;
        p += base == 8 ? 1 : 2;
        n -= base == 8 ? 1 : 2;
        if (!n)
            return false;
    }
    for (; n > 0; n--, p++) {
        char c     = *p >= '0' && *p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10;
        int  digit = isxdigit((unsigned char)*p) ? c : base;
        if (digit >= base)
            return false;
        *number = *number * base + digit;
    }
    return true;
}

// `width` is 0 for double, 1 for float and 2 for long double.
static Node *builtin_nan(VirtualMachine *vm, Token **rest, Token *tok,
                         int width, bool signaling) {
    Type *const types[] = {ty_double, ty_float, ty_ldouble};
    Token      *start = tok, *args = skip(vm, tok->next, "(");
    uint64_t    number;
    if (!nan_number(args, &number)) {
        if (signaling)
            error_tok(vm, args, "%.*s needs a string literal with a number",
                      (int)start->len, start->loc);
        return funcall(vm, rest, args,
                       new_var_node(vm, vm->compiler.builtin_nan[width], start),
                       NULL);
    }
    assign(vm, &tok, args);
    *rest                        = skip(vm, tok, ")");
    Node *node                   = new_node(vm, ND_NUM, start);
    node_lit_mut(vm, node)->fval = fp_quiet_nan(number, width == 1 ? 4 : 8);
    node_lit_mut(vm, node)->snan = signaling;
    node->ty                     = types[width];
    return node;
}

// A struct __cccc_va_list, which the VM's va_arg walks: the variadic arguments
// left in registers were spilled below the frame pointer, the others are in
// the caller's frame. src/stdlib/va_ffi_helper.h mirrors the first three
// members. A native build folds sizeof(va_list) against this layout but uses
// the host's, of at most 32 bytes; `__reserved` keeps the folded size larger.
Type *cc_va_list_type(VirtualMachine *vm) {
    Token *name = tokenize(vm, new_file(vm, "<built-in>", 1,
                                        "reg_ptr stack_ptr reg_count "
                                        "__reserved __cccc_va_list"));
    Type  *bytes   = pointer_to(vm, ty_char);
    Type  *types[] = {bytes, bytes, ty_int, array_of(vm, ty_char, 40)};
    Type  *ty      = struct_type(vm);
    Member **link  = &type_agg_mut(vm, ty)->members;
    for (int i = 0; i < 4; i++, name = name->next) {
        Member *m = arena_alloc(&vm->compiler.parser_arena, sizeof(Member));
        memset(m, 0, sizeof(Member));
        m->ty     = types[i];
        m->tok    = name;
        m->name   = name;
        m->idx    = i;
        m->align  = types[i]->align;
        m->offset = ty->size;
        ty->size += types[i]->size;
        *link     = m;
        link      = &m->next;
    }
    ty->align = 8;
    ty->size  = align_to(ty->size, 8);
    push_tag_scope(vm, name, ty);
    return ty;
}

// By members: every pass and every reload makes the type anew.
bool type_is_cccc_va_list(Type *ty) {
    static const char *const names[] = {"reg_ptr", "stack_ptr", "reg_count",
                                        "__reserved"};
    static const TypeKind kinds[] = {TY_PTR, TY_PTR, TY_INT, TY_ARRAY};
    if (!ty || ty->kind != TY_STRUCT)
        return false;
    Member *m = type_agg(ty)->members;
    for (int i = 0; i < 4; i++, m = m->next)
        if (!m || !m->name || !equal(m->name, (char *)names[i]) || !m->ty ||
            m->ty->kind != kinds[i])
            return false;
    return !m;
}

// `list->member`, by the member's index.
static Node *va_member(VirtualMachine *vm, Obj *list, int idx, Token *tok) {
    Node *object = new_unary(vm, ND_DEREF, new_var_node(vm, list, tok), tok);
    Node *node   = new_unary(vm, ND_MEMBER, object, tok);
    node->member = type_agg(list->ty->base)->members;
    while (idx--)
        node->member = node->member->next;
    return node;
}

static Node *va_set(VirtualMachine *vm, Obj *list, int idx, Node *value,
                    Token *tok) {
    return new_binary(vm, ND_ASSIGN, va_member(vm, list, idx, tok), value, tok);
}

static Node *va_frame(VirtualMachine *vm, int which, Token *tok) {
    Node *node = new_node(vm, ND_VA_NAMED_COUNT, tok);
    node->ty   = ty_int;
    node->val  = which;
    return node;
}

static void va_check(VirtualMachine *vm, Token *start, Node *ap) {
    add_type(vm, ap);
    if (ap->ty->kind != TY_ERROR && !type_is_cccc_va_list(ap->ty))
        error_tok(vm, ap->tok, "'%.*s' needs a va_list", start->len,
                  start->loc);
}

// `list = &ap`, so that `ap` is evaluated once.
static Node *va_open(VirtualMachine *vm, Token *start, Token *tok, Obj **list) {
    Node *ap = assign(vm, &tok, tok);
    add_type(vm, ap);
    *list = new_lvar(vm, "", 0, pointer_to(vm, unqualified(vm, ap->ty)));
    return new_binary(vm, ND_ASSIGN, new_var_node(vm, *list, start),
                      new_cast(vm, new_unary(vm, ND_ADDR, ap, start),
                               (*list)->ty),
                      start);
}

// The next argument's slot: `list->reg_count > 0 ? (list->reg_count -= 1,
// list->reg_ptr -= 8, list->reg_ptr + 8) : (list->stack_ptr += 8,
// list->stack_ptr - 8)`.
static Node *va_slot(VirtualMachine *vm, Obj *list, Token *tok) {
    enum { REG_PTR, STACK_PTR, REG_COUNT };
#define STEP(member, n)                                                        \
    va_set(vm, list, member,                                                   \
           new_add(vm, va_member(vm, list, member, tok), new_num(vm, n, tok),  \
                   tok),                                                       \
           tok)
#define AT(member, n)                                                          \
    new_add(vm, va_member(vm, list, member, tok), new_num(vm, n, tok), tok)
    Node *reg =
        new_binary(vm, ND_COMMA, STEP(REG_PTR, -8), AT(REG_PTR, 8), tok);
    reg = new_binary(vm, ND_COMMA, STEP(REG_COUNT, -1), reg, tok);
    Node *stack =
        new_binary(vm, ND_COMMA, STEP(STACK_PTR, 8), AT(STACK_PTR, -8), tok);
#undef STEP
#undef AT
    Node *node = new_node(vm, ND_COND, tok);
    node_ctl_mut(vm, node)->cond =
        new_binary(vm, ND_LT, new_num(vm, 0, tok),
                   va_member(vm, list, REG_COUNT, tok), tok);
    node_ctl_mut(vm, node)->then = reg;
    node_ctl_mut(vm, node)->els  = stack;
    return node;
}

static Node *va_load(VirtualMachine *vm, Node *address, Type *ty, Token *tok) {
    return new_unary(vm, ND_DEREF, new_cast(vm, address, pointer_to(vm, ty)),
                     tok);
}

// __builtin_va_start(ap, last), __builtin_va_arg(ap, type),
// __builtin_va_copy(dest, src) and __builtin_va_end(ap). The node returned is
// what the VM runs; `va_form` and its operands are what a native build prints.
// Those are parsed a second time, so that the two share no node.
static Node *va_builtin(VirtualMachine *vm, Token **rest, Token *start) {
    int form = equal(start, "__builtin_va_start")  ? VA_START
               : equal(start, "__builtin_va_arg")  ? VA_ARG
               : equal(start, "__builtin_va_copy") ? VA_COPY
               : equal(start, "__builtin_va_end")  ? VA_END
                                                   : VA_NONE;
    if (form == VA_NONE)
        return NULL;
    Token *first = skip(vm, start->next, "("), *tok = first;
    Node  *ap = assign(vm, &tok, tok), *last = NULL, *src = NULL, *impl;
    Type  *type = NULL;
    Obj   *list = NULL;
    va_check(vm, start, ap);
    if (form == VA_END) {
        impl = new_cast(vm, new_num(vm, 0, start), ty_void);
    } else if (form == VA_COPY) {
        Token *second = skip(vm, tok, ",");
        src           = assign(vm, &tok, second);
        va_check(vm, start, src);
        Node *dest = assign(vm, &first, first);
        impl = new_binary(vm, ND_ASSIGN, dest, assign(vm, &second, second),
                          start);
        impl = new_cast(vm, impl, ty_void);
    } else if (form == VA_START) {
        if (equal(tok, ",")) {
            last = assign(vm, &tok, tok->next);
            add_type(vm, last);
            // C23 ignores any further arguments.
            for (int depth = 0; tok->kind != TK_EOF; tok = tok->next) {
                if (equal(tok, "("))
                    depth++;
                else if (equal(tok, ")") && depth-- == 0)
                    break;
            }
        } else if (vm->compiler.c_std < CCCC_STD_C23) {
            error_tok(vm, start, "'va_start' needs the last named parameter "
                                 "before C23");
        }
        Node *open  = va_open(vm, start, first, &list);
        Node *frame = new_node(vm, ND_FRAME_ADDR, start);
        frame->ty   = pointer_to(vm, ty_char);
        Node *frame2 = new_node(vm, ND_FRAME_ADDR, start);
        frame2->ty   = frame->ty;
        impl = va_set(vm, list, 0,
                      new_add(vm, frame, va_frame(vm, 0, start), start), start);
        impl = new_binary(
            vm, ND_COMMA, impl,
            va_set(vm, list, 1,
                   new_add(vm, frame2, va_frame(vm, 1, start), start), start),
            start);
        impl = new_binary(vm, ND_COMMA, impl,
                          va_set(vm, list, 2, va_frame(vm, 2, start), start),
                          start);
        impl = new_cast(vm, new_binary(vm, ND_COMMA, open, impl, start),
                        ty_void);
    } else {
        tok        = skip(vm, tok, ",");
        type       = typename(vm, &tok, tok);
        Node *open = va_open(vm, start, first, &list);
        Node *slot = va_slot(vm, list, start);
        if (type->kind == TY_FLOAT) // passed as a double
            impl = va_load(vm, slot, ty_double, start);
        else if (type->kind == TY_STRUCT || type->kind == TY_UNION ||
                 is_complex(type)) // passed by address
            impl = va_load(
                vm, va_load(vm, slot, pointer_to(vm, ty_void), start), type,
                start);
        else
            impl = va_load(vm, slot, type, start);
        impl = new_binary(vm, ND_COMMA, open, impl, start);
    }
    *rest = skip(vm, tok, ")");
    add_type(vm, impl);
    NodeMisc *misc = node_misc_mut(vm, impl);
    misc->va_form  = form;
    misc->va_ap    = ap;
    misc->va_last  = last;
    misc->va_src   = src;
    misc->va_type  = type;
    return impl;
}

static Node *primary(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;

    if (names_type_method(vm, tok)) {
        Node *call = type_method_call(vm, rest, tok);
        if (call)
            return call;
    }

    // C23 true/false/nullptr - only when actually classified as keywords
    // (pre-C23 these are downgraded to TK_IDENT and may be used as
    // ordinary identifiers).
    if (tok->kind == TK_KEYWORD && equal(tok, "true")) {
        *rest      = tok->next;
        Node *node = new_num(vm, 1, start);
        node->ty   = ty_bool;
        return node;
    }

    if (tok->kind == TK_KEYWORD && equal(tok, "false")) {
        *rest      = tok->next;
        Node *node = new_num(vm, 0, start);
        node->ty   = ty_bool;
        return node;
    }

    if (tok->kind == TK_KEYWORD && equal(tok, "nullptr")) {
        *rest      = tok->next;
        Node *node = new_num(vm, 0, start);
        node->ty   = ty_nullptr_t;
        return node;
    }

    if (equal(tok, "(") && equal(tok->next, "{")) {
        // This is a GNU statement expresssion.
        Node *node        = new_node(vm, ND_STMT_EXPR, tok);
        Obj  *initialized = vm->compiler.initializing_var;
        node->body =
            cc_stmt_expr_body(vm, compound_stmt(vm, &tok, tok->next->next, NULL));
        vm->compiler.initializing_var = initialized;
        *rest      = skip(vm, tok, ")");
        return node;
    }

    if (equal(tok, "(")) {
        Node *node = expr(vm, &tok, tok->next);
        *rest      = skip(vm, tok, ")");
        return node;
    }

    if (equal(tok, "sizeof") && equal(tok->next, "(") &&
        is_type_name_start(vm, tok->next->next)) {
        Type *ty = typename(vm, &tok, tok->next->next);
        *rest    = skip(vm, tok, ")");
        check_sizeof_operand(vm, start, ty, "sizeof");

        if (ty->kind == TY_VLA) {
            if (type_arr(ty)->vla_size)
                return new_var_node(vm, type_arr(ty)->vla_size, tok);

            Node *lhs = compute_vla_size(vm, ty, tok);
            Node *rhs = vla_size_node(vm, ty, tok);
            return new_binary(vm, ND_COMMA, lhs, rhs, tok);
        }

        Node *sn               = new_ulong(vm, ty->size, start);
        sn->is_sizeof_ptr_expr = (ty->kind == TY_PTR);
        node_misc_mut(vm, sn)->layout_ty = ty;
        return sn;
    }

    if (equal(tok, "sizeof")) {
        vm->compiler.unevaluated++;
        Node *node = unary(vm, rest, tok->next);
        add_type(vm, node);
        vm->compiler.unevaluated--;
        cc_reject_dependent(vm, node);
        cc_reject_bitfield_operand(vm, tok, node, "sizeof");
        Type *operand = undecayed_type(node);
        check_sizeof_operand(vm, tok, operand, "sizeof");
        if (node->ty->kind == TY_VLA) {
            Node *size = vla_size_node(vm, node->ty, tok);
            // A VLA-typed operand is evaluated (C11 6.5.3.4p2); only one
            // that assigns (a cast's size temporaries) is observable.
            if (node_assigns(node))
                size = new_binary(vm, ND_COMMA, new_cast(vm, node, ty_void),
                                  size, tok);
            return size;
        }
        Node *sn               = new_ulong(vm, operand->size, tok);
        sn->is_sizeof_ptr_expr = (operand->kind == TY_PTR);
        node_misc_mut(vm, sn)->layout_ty = operand;
        return sn;
    }

    bool is_c_alignof = equal(tok, "_Alignof") ||
                        (tok->kind == TK_KEYWORD && equal(tok, "alignof"));
    bool is_gnu_alignof = equal(tok, "__alignof__") || equal(tok, "__alignof");
    if ((is_c_alignof || is_gnu_alignof) && equal(tok->next, "(") &&
        is_type_name_start(vm, tok->next->next)) {
        Type *ty = typename(vm, &tok, tok->next->next);
        *rest    = skip(vm, tok, ")");
        check_alignof_operand(vm, start, ty);
        Node *sn = new_ulong(vm, operand_alignof(ty), tok);
        // The host's compiler may align functions differently.
        if (ty->kind != TY_FUNC) {
            node_misc_mut(vm, sn)->layout_ty = ty;
            node_misc_mut(vm, sn)->layout_is_align =
                is_gnu_alignof ? LAYOUT_ALIGN_GNU : LAYOUT_ALIGN;
        }
        return sn;
    }

    if (is_c_alignof || is_gnu_alignof) {
        vm->compiler.unevaluated++;
        Node *node = unary(vm, rest, tok->next);
        add_type(vm, node);
        vm->compiler.unevaluated--;
        cc_reject_dependent(vm, node);
        cc_reject_bitfield_operand(vm, tok, node, "_Alignof");
        Type *operand = undecayed_type(node);
        check_alignof_operand(vm, tok, operand);
        int align = operand_alignof(operand);
        if (node->kind == ND_VAR && node->var &&
            (node->var->align_set || node->var->align > align))
            align = node->var->align;
        else if (node->kind == ND_MEMBER && node->member &&
                 node->member->align > align)
            align = node->member->align;
        Node *sn = new_ulong(vm, align, tok);
        // Only a type's own alignment can be re-materialized from the host.
        // The operand is an expression, so gcc does not cap it.
        if (operand->kind != TY_FUNC && align == operand->align) {
            node_misc_mut(vm, sn)->layout_ty       = operand;
            node_misc_mut(vm, sn)->layout_is_align = LAYOUT_ALIGN_GNU;
        }
        return sn;
    }

    if (equal(tok, "_Generic")) {
        if (vm->compiler.c_std < CCCC_STD_C11)
            warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                     "'_Generic' is a C11 extension");
        return generic_selection(vm, rest, tok->next);
    }

    if (equal(tok, "__builtin_offsetof"))
        return builtin_offsetof(vm, rest, tok);

    if (equal(tok, "__builtin_shufflevector")) {
        tok       = skip(vm, tok->next, "(");
        Node *a   = assign(vm, &tok, tok);
        tok       = skip(vm, tok, ",");
        Node *b   = assign(vm, &tok, tok);
        Node  head = {}, *cur = &head;
        while (consume(vm, &tok, tok, ","))
            cur = cur->next = assign(vm, &tok, tok);
        *rest = skip(vm, tok, ")");
        return vector_shuffle(vm, a, b, head.next, start);
    }

    if (equal(tok, "__builtin_convertvector")) {
        tok       = skip(vm, tok->next, "(");
        Node *vec = assign(vm, &tok, tok);
        tok       = skip(vm, tok, ",");
        Type *to  = typename(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        return vector_convert(vm, vec, to, start);
    }

    if (equal(tok, "__builtin_types_compatible_p")) {
        tok      = skip(vm, tok->next, "(");
        Type *t1 = typename(vm, &tok, tok);
        tok      = skip(vm, tok, ",");
        Type *t2 = typename(vm, &tok, tok);
        *rest    = skip(vm, tok, ")");
        // honors pointee (and deeper) qualifiers -- `char *` and
        // `const char *` are not compatible -- but ignores top-level cvr
        // qualifiers, matching gcc/clang. Top-level `_Atomic` and an array
        // element's `_Atomic` are significant, as in clang (see
        // docs/types.md).
        return new_num(vm, is_compatible_qualified(t1, t2), start);
    }

    // __builtin_classify_type(expr) (GCC extension): returns a small integer
    // classifying expr's type. Only the operand's *type* is used -- exactly
    // like sizeof(expr) above, the expression is parsed to recover its type
    // and then discarded, so it is never emitted/evaluated (side effects in
    // expr, e.g. `x++`, do not occur). The codes below follow gcc's
    // typeclass.h where a matching CCCC type exists.

    if (equal(tok, "__builtin_classify_type")) {
        tok           = skip(vm, tok->next, "(");
        Node *operand = assign(vm, &tok, tok);
        *rest         = skip(vm, tok, ")");
        add_type(vm, operand);
        cc_reject_dependent(vm, operand);
        return new_num(vm, classify_type_code(operand->ty), start);
    }

    // __builtin_choose_expr(const-expr, expr1, expr2)
    //   Selects expr1 if const-expr is non-zero, else expr2, at compile time.
    //   The result carries the *type* of the chosen arm (unlike "?:", which
    //   fuses both arms via the usual arithmetic conversions).  The unchosen
    //   arm is parsed but discarded, so it is never type-checked against the
    //   chosen one nor emitted.  This is what <stdarg.h>'s va_arg relies on to
    //   give the correct type for the requested argument.
    if (equal(tok, "__builtin_choose_expr")) {
        tok          = skip(vm, tok->next, "(");
        bool cond    = eval_truthy(
            vm, cc_expand_const_macro_calls(vm, conditional(vm, &tok, tok)));
        tok          = skip(vm, tok, ",");
        Node *e1     = assign(vm, &tok, tok);
        tok          = skip(vm, tok, ",");
        Node *e2     = assign(vm, &tok, tok);
        *rest        = skip(vm, tok, ")");
        return cond ? e1 : e2;
    }

    if (!strncmp(tok->loc, "__builtin_va_", 13)) {
        Node *node = va_builtin(vm, rest, tok);
        if (node)
            return node;
    }

    if (equal(tok, "__builtin_compare_and_swap")) {
        Node *node     = new_node(vm, ND_CAS, tok);
        tok            = skip(vm, tok->next, "(");
        node_atom_mut(vm, node)->cas_addr = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        node_atom_mut(vm, node)->cas_old  = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        node_atom_mut(vm, node)->cas_new  = assign(vm, &tok, tok);
        *rest          = skip(vm, tok, ")");
        return node;
    }

    // __builtin_atomic_load(addr) — atomic tagged load; emits ALDR opcode
    if (equal(tok, "__builtin_atomic_load")) {
        Node *node = new_node(vm, ND_ALOAD, tok);
        tok        = skip(vm, tok->next, "(");
        node->lhs  = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        return atomic_result(vm, node);
    }

    // __builtin_atomic_store(addr, val) — atomic tagged store; emits ASTR
    // opcode
    if (equal(tok, "__builtin_atomic_store")) {
        Node *node = new_node(vm, ND_ASTORE, tok);
        tok        = skip(vm, tok->next, "(");
        node->lhs  = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        node->rhs  = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        return node;
    }

    // __builtin_atomic_thread_fence(order) / __builtin_atomic_signal_fence
    // — order is not required to be a constant expression (C11
    // specifies these as functions), so it's parsed as a full assignment
    // expression like every other atomic builtin's operands, not const_expr.
    if (equal(tok, "__builtin_atomic_thread_fence") ||
        equal(tok, "__builtin_atomic_signal_fence")) {
        bool  is_signal = equal(tok, "__builtin_atomic_signal_fence");
        Node *node      = new_node(vm, ND_FENCE, tok);
        node->val       = is_signal ? 1 : 0;
        tok             = skip(vm, tok->next, "(");
        node->lhs       = assign(vm, &tok, tok);
        node->atomic_mo = atomic_order(vm, node->lhs);
        *rest           = skip(vm, tok, ")");
        return node;
    }

    // GCC/Clang __atomic_* builtin family, added to let cccc's own
    // src/stdlib/threads.c self-host (it calls __atomic_compare_exchange_n
    // directly, not through <stdatomic.h>'s __builtin_* spellings above).
    // Every memory-order argument is parsed as a full assignment expression
    // (not const_expr -- C11 makes these functions, matching the reasoning
    // on __builtin_atomic_thread_fence just above). A constant order is kept
    // on the node for the a native build serializer; a computed one, and the VM,
    // are seq_cst, which is never weaker than any order a caller can request.
    if (equal(tok, "__atomic_load_n")) {
        Node *node = new_node(vm, ND_ALOAD, tok);
        tok        = skip(vm, tok->next, "(");
        node->lhs  = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        node->atomic_mo = atomic_order_arg(vm, &tok, tok);
        *rest = skip(vm, tok, ")");
        return atomic_result(vm, node);
    }

    if (equal(tok, "__atomic_store_n")) {
        Node *node = new_node(vm, ND_ASTORE, tok);
        tok        = skip(vm, tok->next, "(");
        node->lhs  = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        node->rhs  = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        node->atomic_mo = atomic_order_arg(vm, &tok, tok);
        *rest = skip(vm, tok, ")");
        return node;
    }

    if (equal(tok, "__atomic_exchange_n")) {
        Node *node = new_node(vm, ND_EXCH, tok);
        tok        = skip(vm, tok->next, "(");
        node->lhs  = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        node->rhs  = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        node->atomic_mo = atomic_order_arg(vm, &tok, tok);
        *rest = skip(vm, tok, ")");
        return atomic_result(vm, node);
    }

    if (equal(tok, "__atomic_compare_exchange_n")) {
        // (obj, *expected, desired, weak, order_success, order_failure) ->
        // bool. The VM's CAS never fails spuriously, so weak is strong there;
        // a native build emits the recorded flag and orders.
        Node *node     = new_node(vm, ND_CAS, tok);
        tok            = skip(vm, tok->next, "(");
        node_atom_mut(vm, node)->cas_addr = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        node_atom_mut(vm, node)->cas_old  = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        node_atom_mut(vm, node)->cas_new  = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        node->atomic_weak    = atomic_weak_arg(vm, &tok, tok);
        tok = skip(vm, tok, ",");
        node->atomic_mo      = atomic_order_arg(vm, &tok, tok);
        tok = skip(vm, tok, ",");
        node->atomic_mo_fail = atomic_order_arg(vm, &tok, tok);
        *rest = skip(vm, tok, ")");
        return node;
    }

    Node *generic = atomic_generic(vm, rest, tok);
    if (generic)
        return generic;

    // __atomic_thread_fence/__atomic_signal_fence: identical signature to
    // the __builtin_* spellings above, just the GCC name.
    if (equal(tok, "__atomic_thread_fence") ||
        equal(tok, "__atomic_signal_fence")) {
        bool  is_signal = equal(tok, "__atomic_signal_fence");
        Node *node      = new_node(vm, ND_FENCE, tok);
        node->val       = is_signal ? 1 : 0;
        tok             = skip(vm, tok->next, "(");
        node->lhs       = assign(vm, &tok, tok);
        node->atomic_mo = atomic_order(vm, node->lhs);
        *rest           = skip(vm, tok, ")");
        return node;
    }

    // __atomic_fetch_{add,sub,and,or,xor} (fetch-then-op, returns the OLD
    // value) and the __c11_atomic_fetch_* spellings -- a CAS retry loop, same
    // shape as to_assign()'s `_Atomic x op= y` desugar (src/core/parse_expr.c)
    // minus that desugar's lvalue handling: these builtins take a plain
    // pointer expression.
    {
        static const struct {
            const char *fetch_first_name; // __atomic_fetch_OP
            const char *c11_fetch_first;  // __c11_atomic_fetch_OP
            NodeKind    op_kind;
        } fetch_ops[] = {
            {"__atomic_fetch_add", "__c11_atomic_fetch_add", ND_ADD},
            {"__atomic_fetch_sub", "__c11_atomic_fetch_sub", ND_SUB},
            {"__atomic_fetch_and", "__c11_atomic_fetch_and", ND_BITAND},
            {"__atomic_fetch_or", "__c11_atomic_fetch_or", ND_BITOR},
            {"__atomic_fetch_xor", "__c11_atomic_fetch_xor", ND_BITXOR},
        };
        for (size_t i = 0; i < sizeof(fetch_ops) / sizeof(fetch_ops[0]); i++) {
            bool scaled = false;
            if (equal(tok, (char *)fetch_ops[i].c11_fetch_first))
                scaled = true;
            else if (!equal(tok, (char *)fetch_ops[i].fetch_first_name))
                continue;

            tok           = skip(vm, tok->next, "(");
            Node *obj     = assign(vm, &tok, tok);
            tok           = skip(vm, tok, ",");
            Node *valexpr = assign(vm, &tok, tok);
            tok           = skip(vm, tok, ",");
            uint8_t mo    = atomic_order_arg(vm, &tok, tok);
            *rest         = skip(vm, tok, ")");
            return build_atomic_fetch_op(vm, tok, obj, valexpr,
                                         fetch_ops[i].op_kind, scaled, mo);
        }
    }

    // __builtin_frame_address(0) - returns the current frame's base pointer
    if (equal(tok, "__builtin_frame_address")) {
        tok = skip(vm, tok->next, "(");
        // Only level 0 is supported (current frame)
        int level = const_int_expr(vm, &tok, tok);
        if (level != 0)
            error_tok(vm, tok, "__builtin_frame_address only supports level 0");
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_FRAME_ADDR, start);
        node->ty   = pointer_to(vm, ty_void);
        return node;
    }

    // __builtin_return_address(n) - returns the return address of the nth
    // caller frame. The returned value is a VM bytecode offset (Pc, uint32_t)
    // cast to void*, NOT a host machine address. This differs from
    // __builtin_frame_address which returns bp as a real host pointer. Returns
    // NULL past the outermost frame. Lowered to the RETADDR opcode which walks
    // the saved-bp chain at runtime and bounds-checks each step against the
    // live stack region.
    if (equal(tok, "__builtin_return_address")) {
        tok        = skip(vm, tok->next, "(");
        int level  = const_int_expr(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_RETURN_ADDR, start);
        node->val  = level;
        node->ty   = pointer_to(vm, ty_void);
        return node;
    }

    // __builtin_pc_function_name(pc) — map a VM bytecode pc (void*) to the
    // name of the enclosing C function.  Composes with
    // __builtin_return_address:
    //   const char *fn =
    //   __builtin_pc_function_name(__builtin_return_address(0));
    // Returns NULL if the pc is NULL or falls outside all known function
    // ranges. Works in all builds; does NOT require -g. Lowered to a CALLF to
    // the __cccc_pc_to_name FFI shim registered by cc_load_symbolize_runtime.
    if (equal(tok, "__builtin_pc_function_name")) {
        tok        = skip(vm, tok->next, "(");
        Node *arg  = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_unary(
            vm, ND_FUNCALL,
            new_var_node(vm, vm->compiler.builtin_pc_to_name, arg->tok),
            arg->tok);
        node->func_ty = vm->compiler.builtin_pc_to_name->ty;
        node->ty      = vm->compiler.builtin_pc_to_name->ty->return_ty;
        node->args    = arg;
        add_type(vm, arg);
        return node;
    }

    // __builtin_pc_source_location(pc, &file, &line) — map a VM bytecode pc
    // (void*) to a source file name and line number.  Returns 1 on success,
    // 0 if the source map is unavailable (requires -g) or the pc is unknown.
    // On success, *file and *line are set; on failure both are zeroed.
    // Composes with __builtin_return_address:
    //   const char *file; int line;
    //   __builtin_pc_source_location(__builtin_return_address(0), &file,
    //   &line);
    // Lowered to a CALLF to the __cccc_pc_to_source FFI shim.
    if (equal(tok, "__builtin_pc_source_location")) {
        tok            = skip(vm, tok->next, "(");
        Node *pc_arg   = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        Node *file_arg = assign(vm, &tok, tok);
        tok            = skip(vm, tok, ",");
        Node *line_arg = assign(vm, &tok, tok);
        *rest          = skip(vm, tok, ")");
        Node *node     = new_unary(
            vm, ND_FUNCALL,
            new_var_node(vm, vm->compiler.builtin_pc_to_source, pc_arg->tok),
            pc_arg->tok);
        node->func_ty  = vm->compiler.builtin_pc_to_source->ty;
        node->ty       = vm->compiler.builtin_pc_to_source->ty->return_ty;
        node->args     = pc_arg;
        pc_arg->next   = file_arg;
        file_arg->next = line_arg;
        add_type(vm, pc_arg);
        add_type(vm, file_arg);
        add_type(vm, line_arg);
        return node;
    }

    // __builtin_object_size(ptr, type) — compile-time object size.
    //
    // The `type` argument encodes two independent bits:
    //   bit 0 == 0: whole base object (type 0 or 2)
    //   bit 0 == 1: nearest surrounding subobject (type 1 or 3)
    //   bit 1 == 0: unknown fallback = (size_t)-1 (maximum, type 0 or 1)
    //   bit 1 == 1: unknown fallback = 0          (minimum, type 2 or 3)
    //
    // For objects of statically known size (local/global arrays, scalars,
    // struct members accessed via constant-offset chains) we compute the exact
    // remaining byte count.  For anything else — function-parameter pointers,
    // non-constant indices, heap allocations — we fall back to the conservative
    // estimate, preserving _FORTIFY_SOURCE safety.
    //
    // Ternary (cond ? a : b) pointers: resolve both branches independently and
    // combine with max (type 0/1) or min (type 2/3), matching GCC behavior.
    // Union member access is handled by objsize_resolve_lvalue's ND_MEMBER case
    // (offset == 0 for all union members; base_size reflects the whole union).
    //
    // The ptr argument is not evaluated (no side-effects emitted), matching
    // GCC. Runtime sizing is a separate builtin
    // (__builtin_dynamic_object_size).
    if (equal(tok, "__builtin_object_size")) {
        tok          = skip(vm, tok->next, "(");
        Node *ptr    = assign(vm, &tok, tok);
        tok          = skip(vm, tok, ",");
        int type_arg = const_int_expr(vm, &tok, tok);
        *rest        = skip(vm, tok, ")");
        return cc_objsize_query(vm, ptr, type_arg, false, start);
    }

    // __builtin_dynamic_object_size(ptr, type) — runtime object-size query.
    //
    // GCC semantics mirror __builtin_object_size, with one key difference: when
    // the object's size cannot be determined at compile time we emit a DYNOBJSZ
    // opcode that looks up the heap block's requested size at runtime, rather than
    // falling back unconditionally to a conservative constant.
    //
    // The `type` argument encodes the same two bits as __builtin_object_size:
    //   bit 0 == 0: whole base object (type 0 or 2)
    //   bit 0 == 1: nearest surrounding subobject (type 1 or 3)
    //   bit 1 == 0: unknown fallback = (size_t)-1 (type 0 or 1)
    //   bit 1 == 1: unknown fallback = 0           (type 2 or 3)
    //
    // Static fold: we first try objsize_resolve_ptr.  If it succeeds (the
    // pointer's backing object is statically known — stack/global/constant
    // offset chain), we emit an ND_NUM constant, identical to the compile-time
    // builtin.  This ensures correctness for all cases the static pass handles.
    //
    // Runtime path: for pointers not resolved statically (heap allocations,
    // function-parameter pointers, non-constant indices) we build an
    // ND_DYNOBJ_SIZE node that evaluates `ptr` and emits DYNOBJSZ.  For VM
    // heap allocations the opcode looks up the containing block in the heap
    // allocator, so both base pointers and interior pointers (p + k) resolve
    // to requested size - offset; for all other pointers it returns the
    // conservative fallback.
    //
    // Type 1/3 never folds a member whose object is unknown: the runtime
    // answer for the whole object can be smaller than the member (a truncated
    // allocation), so DYNOBJSZ takes the minimum of the two.
    if (equal(tok, "__builtin_dynamic_object_size")) {
        tok          = skip(vm, tok->next, "(");
        Node *ptr    = assign(vm, &tok, tok);
        tok          = skip(vm, tok, ",");
        int type_arg = const_int_expr(vm, &tok, tok);
        *rest        = skip(vm, tok, ")");
        return cc_objsize_query(vm, ptr, type_arg, true, start);
    }

    // __builtin_huge_val() -> double infinity
    if (equal(tok, "__builtin_huge_val")) {
        tok        = skip(vm, tok->next, "(");
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_NUM, start);
        node_lit_mut(vm, node)->fval = HUGE_VAL;
        node->ty   = ty_double;
        return node;
    }

    // __builtin_huge_valf() -> float infinity
    if (equal(tok, "__builtin_huge_valf")) {
        tok        = skip(vm, tok->next, "(");
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_NUM, start);
        node_lit_mut(vm, node)->fval = (float)HUGE_VAL;
        node->ty   = ty_float;
        return node;
    }

    // __builtin_huge_vall() -> long double infinity
    if (equal(tok, "__builtin_huge_vall")) {
        tok        = skip(vm, tok->next, "(");
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_NUM, start);
        node_lit_mut(vm, node)->fval = HUGE_VAL;
        node->ty   = ty_ldouble;
        return node;
    }

    // __builtin_inf() / __builtin_inff() / __builtin_infl() -> infinity
    if (equal(tok, "__builtin_inf") || equal(tok, "__builtin_infl") ||
        equal(tok, "__builtin_inff")) {
        Type *ty   = equal(tok, "__builtin_inff")   ? ty_float
                     : equal(tok, "__builtin_infl") ? ty_ldouble
                                                    : ty_double;
        tok        = skip(vm, tok->next, "(");
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_NUM, start);
        node_lit_mut(vm, node)->fval = INFINITY;
        node->ty   = ty;
        return node;
    }

    if (tok->len >= 13 && !strncmp(tok->loc, "__builtin_nan", 13)) {
        static const char *const names[] = {
            "__builtin_nan",  "__builtin_nanf",  "__builtin_nanl",
            "__builtin_nans", "__builtin_nansf", "__builtin_nansl"};
        for (int i = 0; i < 6; i++)
            if (equal(tok, names[i]))
                return builtin_nan(vm, rest, tok, i % 3, i >= 3);
    }

    static const struct {
        const char *name;
        FpClass     row;
        NodeKind    test; // compares fpclassify's result with FP_NORMAL
    } classify[] = {
        {"__builtin_isnan", FPC_ISNAN, 0},
        {"__builtin_isinf", FPC_ISINF, 0},
        {"__builtin_signbit", FPC_SIGNBIT, 0},
        {"__builtin_issignaling", FPC_ISSIGNALING, 0},
        {"__builtin_isfinite", FPC_CLASSIFY, ND_LE},
        {"__builtin_isnormal", FPC_CLASSIFY, ND_EQ},
    };
    for (size_t i = 0; i < sizeof(classify) / sizeof(*classify); i++) {
        if (!equal(tok, (char *)classify[i].name))
            continue;
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        Node *node = fpclass_call(vm, classify[i].row, arg, NULL, start);
        if (classify[i].test)
            node = new_binary(vm, classify[i].test,
                              new_num(vm, CCCC_FP_NORMAL, start), node, start);
        return node;
    }

    bool eqsig_any = equal(tok, "__cccc_iseqsig");
    if (eqsig_any || equal(tok, "__builtin_iseqsig")) {
        tok     = skip(vm, tok->next, "(");
        Node *x = assign(vm, &tok, tok);
        tok     = skip(vm, tok, ",");
        Node *y = assign(vm, &tok, tok);
        *rest   = skip(vm, tok, ")");
        return fpclass_call(vm, eqsig_any ? FPC_ISEQSIG_ANY : FPC_ISEQSIG, x, y,
                            start);
    }

    if (equal(tok, "__builtin_fpclassify"))
        return builtin_fpclassify(vm, rest, tok);

    if (equal(tok, "__builtin_tgmath"))
        return parse_builtin_tgmath(vm, rest, tok);

    // <math.h>'s classification macros also take an integer.
    if (equal(tok, "__cccc_floating")) {
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        if (is_dependent(arg->ty)) {
            arg      = new_cast(vm, arg, ty_comptime);
            arg->val = CC_OPEN_FLOATING;
            return arg;
        }
        return is_integer(arg->ty) ? new_cast(vm, arg, ty_double) : arg;
    }

    // __builtin_expect(exp, c) -> exp (branch prediction hint, ignored for now)
    if (equal(tok, "__builtin_expect")) {
        tok       = skip(vm, tok->next, "(");
        Node *exp = assign(vm, &tok, tok);
        tok       = skip(vm, tok, ",");
        Node *c   = assign(vm, &tok, tok);
        (void)c;
        *rest = skip(vm, tok, ")");
        return exp;
    }

    // __builtin_prefetch(addr, [rw], [locality]) -> (void)addr
    // Cache prefetch hint; ignored by the VM. The address operand IS evaluated
    // for side effects (matching GCC). rw and locality are compile-time
    // constant hints that are parsed and discarded.
    if (equal(tok, "__builtin_prefetch")) {
        tok        = skip(vm, tok->next, "(");
        Node *addr = assign(vm, &tok, tok);
        while (consume(vm, &tok, tok, ","))
            (void)assign(vm, &tok, tok); // discard rw / locality hints
        *rest = skip(vm, tok, ")");
        return new_cast(vm, addr, ty_void);
    }

    // __builtin_assume(expr) -> no-op (optimizer hint; expr NOT evaluated)
    // Matches Clang/GCC semantics: the assumption is for the optimizer only;
    // side effects inside expr must not be relied upon.
    if (equal(tok, "__builtin_assume")) {
        tok        = skip(vm, tok->next, "(");
        Node *expr = assign(vm, &tok, tok);
        (void)expr;
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_NULL_EXPR, start);
        node->ty   = ty_void;
        return node;
    }

    // __builtin_constant_p(expr) -> 1 if compile-time constant, 0 otherwise
    if (equal(tok, "__builtin_constant_p")) {
        tok        = skip(vm, tok->next, "(");
        Node *expr = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        add_type(vm, expr);
        // Casts of a string literal stay constant, as in gcc and clang.
        Node *lit = expr;
        while (lit->kind == ND_CAST)
            lit = lit->lhs;
        int is_const = is_const_expr(vm, expr) ||
                       (lit->kind == ND_VAR && lit->var &&
                        lit->var->is_string_literal);
        return new_num(vm, is_const ? 1 : 0, start);
    }

    // __builtin_alloca(size) -> dynamic stack allocation
    if (equal(tok, "__builtin_alloca")) {
        tok        = skip(vm, tok->next, "(");
        Node *sz   = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_unary(
            vm, ND_FUNCALL,
            new_var_node(vm, vm->compiler.builtin_alloca, sz->tok), sz->tok);
        node->func_ty = vm->compiler.builtin_alloca->ty;
        node->ty      = vm->compiler.builtin_alloca->ty->return_ty;
        node->args    = sz;
        add_type(vm, sz);
        return node;
    }

    // __builtin_alloca_with_align(size, align): the builtin_alloca call with
    // the alignment, in bits, as a second argument.
    if (equal(tok, "__builtin_alloca_with_align")) {
        tok         = skip(vm, tok->next, "(");
        Node  *sz   = assign(vm, &tok, tok);
        tok         = skip(vm, tok, ",");
        Token *at   = tok;
        Node  *al   = assign(vm, &tok, tok);
        *rest       = skip(vm, tok, ")");
        add_type(vm, al);
        int64_t bits = is_integer(al->ty) && is_const_expr(vm, al)
                           ? eval(vm, al)
                           : 0;
        if (bits < 8 || bits > (int64_t)1 << 31 || (bits & (bits - 1)))
            error_tok(vm, at,
                      "second argument to '__builtin_alloca_with_align' must "
                      "be a constant integer power of 2 between 8 and "
                      "2147483648 bits");
        Node *node = new_unary(
            vm, ND_FUNCALL,
            new_var_node(vm, vm->compiler.builtin_alloca, sz->tok), sz->tok);
        node->func_ty = vm->compiler.builtin_alloca->ty;
        node->ty      = vm->compiler.builtin_alloca->ty->return_ty;
        node->args    = sz;
        sz->next      = new_num(vm, bits, at);
        add_type(vm, sz);
        add_type(vm, sz->next);
        return node;
    }

    // __builtin_strlen(s) -> forward to libc strlen
    if (equal(tok, "__builtin_strlen")) {
        tok        = skip(vm, tok->next, "(");
        Node *arg  = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_unary(
            vm, ND_FUNCALL,
            new_var_node(vm, vm->compiler.builtin_strlen, arg->tok), arg->tok);
        node->func_ty = vm->compiler.builtin_strlen->ty;
        node->ty      = vm->compiler.builtin_strlen->ty->return_ty;
        node->args    = arg;
        add_type(vm, arg);
        return node;
    }

    // __builtin_strcmp(a, b) -> forward to libc strcmp
    if (equal(tok, "__builtin_strcmp")) {
        tok        = skip(vm, tok->next, "(");
        Node *a    = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        Node *b    = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_unary(
            vm, ND_FUNCALL,
            new_var_node(vm, vm->compiler.builtin_strcmp, a->tok), a->tok);
        node->func_ty = vm->compiler.builtin_strcmp->ty;
        node->ty      = vm->compiler.builtin_strcmp->ty->return_ty;
        node->args    = a;
        a->next       = b;
        add_type(vm, a);
        add_type(vm, b);
        return node;
    }

    // __builtin_memset/memcpy/memmove/memcmp -> forward to libc, same
    // pattern as __builtin_strlen/__builtin_strcmp above (a private stub Obj,
    // not in global scope, so this doesn't need -- or conflict with -- the
    // user's own <string.h> declaration on the VM path). Built as an ordinary
    // call.
    Obj *fwd = NULL;
    if (equal(tok, "__builtin_memset"))
        fwd = vm->compiler.builtin_memset;
    else if (equal(tok, "__builtin_memcpy"))
        fwd = vm->compiler.builtin_memcpy;
    else if (equal(tok, "__builtin_memmove"))
        fwd = vm->compiler.builtin_memmove;
    else if (equal(tok, "__builtin_memcmp"))
        fwd = vm->compiler.builtin_memcmp;
    else if (equal(tok, "__builtin_malloc"))
        fwd = vm->compiler.builtin_malloc;
    else if (equal(tok, "__builtin_free"))
        fwd = vm->compiler.builtin_bfree;
    if (fwd) {
        Token *name_tok = tok;
        return funcall(vm, rest, skip(vm, tok->next, "("),
                       new_var_node(vm, fwd, name_tok), NULL);
    }

    // __builtin_fabs/sqrt/floor/... (+ f/l): forward to libm like the mem*
    // builtins above, converting each argument to the parameter type.
    int libm_row, libm_variant;
    int libm_arity =
        tok->kind == TK_IDENT
            ? libm_builtin_lookup(tok->loc, tok->len, &libm_row, &libm_variant)
            : 0;
    if (libm_arity) {
        Obj  *fn   = vm->compiler.builtin_libm[libm_row][libm_variant];
        Node  head = {};
        Node *cur  = &head;
        Type *pty  = fn->ty->params;
        tok        = skip(vm, tok->next, "(");
        for (int i = 0; i < libm_arity; i++, pty = pty->next) {
            if (i)
                tok = skip(vm, tok, ",");
            cur = cur->next = new_cast(vm, assign(vm, &tok, tok), pty);
        }
        *rest = skip(vm, tok, ")");
        double args[3];
        bool   foldable = true;
        int    n        = 0;
        for (Node *a = head.next; a && foldable; a = a->next, n++) {
            Node *v = a;
            while (v->kind == ND_CAST)
                v = v->lhs;
            // The call raises FE_INVALID on a signaling NaN; a fold would hide it.
            foldable = is_const_expr(vm, a) &&
                       !(v->kind == ND_NUM && node_lit(v)->snan);
        }
        long double folded;
        if (foldable) {
            n = 0;
            for (Node *a = head.next; a; a = a->next)
                args[n++] = eval_double(vm, a);
            if (libm_builtin_fold(libm_row, libm_variant, args, &folded)) {
                Node *num = new_node(vm, ND_NUM, start);
                node_lit_mut(vm, num)->fval = folded;
                num->ty   = fn->ty->return_ty;
                return num;
            }
        }
        Node *node =
            new_unary(vm, ND_FUNCALL, new_var_node(vm, fn, head.next->tok),
                      head.next->tok);
        node->func_ty = fn->ty;
        node->ty      = fn->ty->return_ty;
        node->args    = head.next;
        for (Node *a = head.next; a; a = a->next)
            add_type(vm, a);
        return node;
    }

    // __builtin_unreachable() / __builtin_trap() -> BTRAP
    if (equal(tok, "__builtin_unreachable") || equal(tok, "__builtin_trap")) {
        tok        = skip(vm, tok->next, "(");
        *rest      = skip(vm, tok, ")");
        Node *node = new_node(vm, ND_UNREACHABLE, start);
        node->ty   = ty_void;
        return node;
    }

    // ND_BITOP: integer bit-manipulation builtins
    // val encoding: (op_selector << 8) | bit_width
    //   op: 0=CLZ 1=CTZ 2=POPCOUNT 3=PARITY 4=FFS 5=BSWAP
    if (equal(tok, "__builtin_clz") || equal(tok, "__builtin_clzll")) {
        int width = equal(tok, "__builtin_clzll") ? 64 : 32;
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        Node *node = new_unary(vm, ND_BITOP, arg, start);
        node->val  = (0 << 8) | width;
        node->ty   = ty_int;
        return node;
    }

    if (equal(tok, "__builtin_ctz") || equal(tok, "__builtin_ctzll")) {
        int width = equal(tok, "__builtin_ctzll") ? 64 : 32;
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        Node *node = new_unary(vm, ND_BITOP, arg, start);
        node->val  = (1 << 8) | width;
        node->ty   = ty_int;
        return node;
    }

    if (equal(tok, "__builtin_popcount") ||
        equal(tok, "__builtin_popcountll")) {
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        Node *node = new_unary(vm, ND_BITOP, arg, start);
        node->val  = (2 << 8) | 0;
        node->ty   = ty_int;
        return node;
    }

    if (equal(tok, "__builtin_parity") || equal(tok, "__builtin_parityll")) {
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        Node *node = new_unary(vm, ND_BITOP, arg, start);
        node->val  = (3 << 8) | 0;
        node->ty   = ty_int;
        return node;
    }

    if (equal(tok, "__builtin_ffs") || equal(tok, "__builtin_ffsll")) {
        int width = equal(tok, "__builtin_ffsll") ? 64 : 32;
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        Node *node = new_unary(vm, ND_BITOP, arg, start);
        node->val  = (4 << 8) | width;
        node->ty   = ty_int;
        return node;
    }

    if (equal(tok, "__builtin_bswap16") || equal(tok, "__builtin_bswap32") ||
        equal(tok, "__builtin_bswap64")) {
        int bytes = equal(tok, "__builtin_bswap16")   ? 2
                    : equal(tok, "__builtin_bswap32") ? 4
                                                      : 8;
        tok       = skip(vm, tok->next, "(");
        Node *arg = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, arg);
        Node *node = new_unary(vm, ND_BITOP, arg, start);
        node->val  = (5 << 8) | bytes;
        node->ty = (bytes == 2) ? ty_ushort : (bytes == 4) ? ty_uint : ty_ulong;
        return node;
    }

    // ND_OVERFLOW_ARITH: checked arithmetic builtins
    // val: 0=add 1=sub 2=mul; lhs=a, rhs=b, cas_addr=result_ptr
    if (equal(tok, "__builtin_add_overflow") ||
        equal(tok, "__builtin_sub_overflow") ||
        equal(tok, "__builtin_mul_overflow")) {
        int op    = equal(tok, "__builtin_add_overflow")   ? 0
                    : equal(tok, "__builtin_sub_overflow") ? 1
                                                           : 2;
        tok       = skip(vm, tok->next, "(");
        Node *a   = assign(vm, &tok, tok);
        tok       = skip(vm, tok, ",");
        Node *b   = assign(vm, &tok, tok);
        tok       = skip(vm, tok, ",");
        Node *ptr = assign(vm, &tok, tok);
        *rest     = skip(vm, tok, ")");
        add_type(vm, a);
        add_type(vm, b);
        add_type(vm, ptr);
        Node *operands[] = {a, b};
        for (int i = 0; i < 2; i++) {
            Type *ty = operands[i]->ty;
            if (ty->kind == TY_ERROR || is_dependent(ty))
                continue;
            if (!is_integer(ty))
                error_tok(vm, operands[i]->tok,
                          "'%.*s': the operands must be integers", start->len,
                          start->loc);
            if (cc_int_width(ty) > 128)
                error_tok(vm, operands[i]->tok,
                          "'%.*s': a _BitInt over 128 bits is not supported",
                          start->len, start->loc);
        }
        // An array argument names its first element.
        Type *to = ptr->ty->kind == TY_PTR || ptr->ty->kind == TY_ARRAY
                       ? ptr->ty->base
                       : NULL;
        if (to && (to->kind == TY_BOOL || to->kind == TY_ENUM))
            error_tok(vm, ptr->tok,
                      "'%.*s': the result cannot be %s; use an integer "
                      "variable",
                      start->len, start->loc,
                      to->kind == TY_BOOL ? "a bool" : "an enum");
        if (!to || !is_integer(to) || to->is_const || to->is_atomic)
            error_tok(vm, ptr->tok,
                      "__builtin_*_overflow: third argument must be a pointer "
                      "to a non-const integer type");
        if (cc_int_width(to) > 128)
            error_tok(vm, ptr->tok,
                      "'%.*s': a _BitInt over 128 bits is not supported",
                      start->len, start->loc);
        Node *node     = new_node(vm, ND_OVERFLOW_ARITH, start);
        node->lhs      = a;
        node->rhs      = b;
        node_atom_mut(vm, node)->cas_addr = ptr;
        node->val      = op;
        node->ty       = ty_int;
        if (cc_overflow_is_call(node))
            vm->compiler.overflow_calls = true;
        return node;
    }

    if (equal(tok, "__cccc_cmplx") || equal(tok, "__cccc_cmplxf") ||
        equal(tok, "__cccc_cmplxl")) {
        Type *ty   = equal(tok, "__cccc_cmplxf")   ? ty_fcomplex
                     : equal(tok, "__cccc_cmplxl") ? ty_ldcomplex
                                                   : ty_dcomplex;
        tok        = skip(vm, tok->next, "(");
        Node *real = assign(vm, &tok, tok);
        tok        = skip(vm, tok, ",");
        Node *imag = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        return new_complex_node(vm, real, imag, ty, start);
    }

    if (equal(tok, "__cccc_creal") || equal(tok, "__cccc_crealf") ||
        equal(tok, "__cccc_creall") || equal(tok, "__cccc_cimag") ||
        equal(tok, "__cccc_cimagf") || equal(tok, "__cccc_cimagl")) {
        bool  imag_part = equal(tok, "__cccc_cimag") ||
                          equal(tok, "__cccc_cimagf") ||
                          equal(tok, "__cccc_cimagl");
        Type *ret_ty =
            (equal(tok, "__cccc_crealf") || equal(tok, "__cccc_cimagf"))
                ? ty_float
            : (equal(tok, "__cccc_creall") || equal(tok, "__cccc_cimagl"))
                ? ty_ldouble
                : ty_double;
        tok        = skip(vm, tok->next, "(");
        Node *arg  = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_unary(vm, ND_COMPLEX, arg, start);
        node->val  = imag_part ? 2 : 1;
        node->ty   = ret_ty;
        return node;
    }

    if (equal(tok, "__cccc_conj") || equal(tok, "__cccc_conjf") ||
        equal(tok, "__cccc_conjl")) {
        Type *ty   = equal(tok, "__cccc_conjf")   ? ty_fcomplex
                     : equal(tok, "__cccc_conjl") ? ty_ldcomplex
                                                  : ty_dcomplex;
        tok        = skip(vm, tok->next, "(");
        Node *arg  = assign(vm, &tok, tok);
        *rest      = skip(vm, tok, ")");
        Node *node = new_unary(vm, ND_COMPLEX, arg, start);
        node->val  = 3;
        node->ty   = ty;
        return node;
    }

    // Block_copy(block) - Apple Blocks extension
    // Copies the descriptor to the heap so the block can safely outlive its
    // declaring stack frame. Calls __cccc_block_copy_impl(desc) which reads
    // desc[1] (the descriptor byte-size) and returns a malloc'd copy.
    if (equal(tok, "Block_copy")) {
        tok              = skip(vm, tok->next, "(");
        Node *block_expr = assign(vm, &tok, tok);
        *rest            = skip(vm, tok, ")");
        add_type(vm, block_expr);

        // The __cccc_block_copy_impl prototype is declared as a builtin (its
        // host implementation is registered in the FFI table by the stdlib).
        Obj *copy_fn = vm->compiler.builtin_block_copy;
        if (!copy_fn) {
            // No stdlib loaded; fall back to returning the block as-is
            return block_expr;
        }

        Node *fn_node = new_var_node(vm, copy_fn, start);
        Node *call    = new_unary(vm, ND_FUNCALL, fn_node, start);
        call->func_ty = copy_fn->ty;
        call->ty      = copy_fn->ty->return_ty;
        call->args    = block_expr;
        return call;
    }

    // Block_release(block) - Apple Blocks extension
    // Frees a heap-allocated block descriptor previously obtained via
    // Block_copy. Only call on blocks returned by Block_copy; calling on a
    // stack block is UB.
    if (equal(tok, "Block_release")) {
        tok              = skip(vm, tok->next, "(");
        Node *block_expr = assign(vm, &tok, tok);
        *rest            = skip(vm, tok, ")");
        add_type(vm, block_expr);

        // Prefer a user-declared free() prototype (e.g. from <stdlib.h>);
        // fall back to the builtin_free prototype so Block_release always
        // works even when <stdlib.h> is not included.
        Obj *free_fn = NULL;
        for (Obj *g = vm->compiler.globals; g; g = g->next)
            if (g->name && strcmp(g->name, "free") == 0) {
                free_fn = g;
                break;
            }
        if (!free_fn)
            free_fn = vm->compiler.builtin_free;

        if (!free_fn) {
            Node *node = new_node(vm, ND_NULL_EXPR, start);
            node->ty   = ty_void;
            return node;
        }

        Node *fn_node = new_var_node(vm, free_fn, start);
        Node *call    = new_unary(vm, ND_FUNCALL, fn_node, start);
        call->func_ty = free_fn->ty;
        call->ty      = ty_void;
        call->args    = block_expr;
        return call;
    }

    if (tok->kind == TK_IDENT) {
        // Variable or enum constant
        VarScope *sc = find_var(vm, tok);
        *rest        = tok->next;

        // repro 2: compile_macro_program isolates the comptime compile
        // by nulling vm->compiler.globals, but never resets vm->compiler.scope
        // -- so if this comptime program is compiled lazily, after cc_parse has
        // already registered some of the runtime TU's own globals (e.g. a
        // deferred global-initializer macro call reached via cc_expand_macros,
        // as opposed to the eager pre-parse path), find_var can still resolve
        // a real runtime Obj through the surviving scope chain. That Obj's
        // data-segment offset belongs to the runtime program, not this
        // isolated macro program, so building a var node from it produces
        // bytecode that reads/writes through a meaningless offset -- observed
        // as a host SIGSEGV at runtime, not a clean compile error. Reject any
        // non-local, non-function global that isn't actually part of this
        // macro program's own (freshly nulled-and-rebuilt) global list, and
        // let it fall through to the ordinary undefined-variable path below.
        // The ^^symbol reflection path (cc_reflect_name()) is deliberately exempt:
        // reaching into the runtime Obj table for its address is that path's
        // entire purpose.
        if (vm->compiler.comptime.in_macro_mode && sc && sc->var && !sc->var->is_local &&
            !sc->var->is_function) {
            bool in_macro_program = false;
            for (Obj *o = vm->compiler.globals; o; o = o->next) {
                if (o == sc->var) {
                    in_macro_program = true;
                    break;
                }
            }
            if (!in_macro_program)
                sc = NULL;
        }

        // the mirror image of guard above. A comptime
        // body's *own source* referencing a demand-driven-spliceable
        // file-scope global (e.g. `int probe = gx;`) causes
        // comptime_index_splice's CDK_OBJECT branch to splice that global
        // in as a first-class part of the comptime program -- storage in
        // the comptime program's own data segment, flagged
        // is_macro_program_global (new_gvar, src/core/parse_core.c). Later,
        // outside macro mode (comptime *execution* calling Quote()/
        // QuoteN()), the runtime file scope is chained onto
        // vm->compiler.scope (macro_context_scope, src/cccc/macros.c) so
        // find_var() resolves that same comptime-program Obj by name --
        // building a var node from it would compile cleanly and silently
        // write/read the comptime program's copy, never the runtime TU's
        // actual global, with no diagnostic at all. Hide it; before the parse
        // the lookup below declares the runtime global instead.
        bool hid_macro_program_global = false;
        if (!vm->compiler.comptime.in_macro_mode && sc && sc->var &&
            !sc->var->is_local && !sc->var->is_function &&
            sc->var->is_macro_program_global && sc->var->is_definition) {
            // only hide a global the comptime program actually
            // *defines* (storage in its own data segment) -- that is the
            // shadowing hazard guards against. A declaration-only
            // extern brought in via `an include in a shared block` (e.g.
            // `extern LObj *ccccl_nil;`) has no storage of its own in either
            // program; codegen emits a plain symbol reference the system linker
            // resolves, so naming it from a Quote() template is legitimate
            // (that is the entire purpose of shared blocks) and must still
            // resolve here.
            sc                       = NULL;
            hid_macro_program_global = true;
        }

        // A call to a comptime function written in generated code is a macro
        // call, not a call of the comptime program's copy of the function.
        if (!vm->compiler.comptime.in_macro_mode && sc && sc->var &&
            sc->var->is_function && sc->var->is_macro_program_global &&
            equal(tok->next, "(") && find_macro_fn(vm, tok))
            sc = NULL;

        // A declaration-only extern of the comptime program has no storage:
        // code generated before the parse needs a declaration in the runtime
        // unit, which the linker ties to the definition.
        if (!vm->compiler.comptime.in_macro_mode && vm->compiler.comptime.in_preparse_calls &&
            vm->compiler.runtime_file_scope && sc && sc->var &&
            !sc->var->is_local && !sc->var->is_function &&
            sc->var->is_macro_program_global && !sc->var->is_definition)
            sc = declare_runtime_extern(vm, sc->var);

        // on a miss during the comptime parse, ask the demand-driven
        // declaration index to splice a matching object/function/enum
        // constant in, then retry once. Deliberately placed AFTER
        // guard above, not before it: find_var() can resolve a *stale*
        // runtime-TU Obj through the surviving scope chain (exactly what
        // rejects), and checking "sc == NULL" before that guard runs
        // would wrongly treat that stale hit as "already resolved, don't
        // bother splicing" and skip straight to the same undefined-variable
        // error was trying to avoid. A freshly spliced object -- which
        // new_gvar prepends to vm->compiler.globals, this compile's own list
        // -- needs no re-check: it is by construction part of
        // "in_macro_program".
        if (!sc &&
            (vm->compiler.comptime.in_macro_mode ||
             vm->compiler.comptime.comptime_splice_active) &&
            cc_comptime_resolve_var(vm, tok))
            sc = find_var(vm, tok);

        if (sc && sc->type_def && equal(tok->next, "(") &&
            (sc->type_def->kind == TY_STRUCT ||
             sc->type_def->kind == TY_UNION || cc_constructors_included(vm)))
            return construction(vm, rest, tok, sc->type_def);

        if (sc) {
            if (sc->quoted)
                return quoted_arg_use(vm, sc->quoted);
            if (sc->var) {
                Node *var_node = object_ref(vm, sc->var, tok);
                if (sc->fn_ty)
                    var_node->ty = pointer_to(vm, sc->fn_ty);
                return var_node;
            }
            if (sc->enum_ty) {
                if (sc->is_deprecated)
                    warn_deprecated_use(vm, tok,
                                        arena_strndup(vm, tok->loc, tok->len),
                                        sc->deprecated_msg);
                Node *num = new_num(vm, sc->enum_val, tok);
                // Use the enum's own type so size/signedness are correct for
                // enums with a C23 underlying type (e.g. unsigned long).
                // except when the enum has no fixed underlying type
                // and every enumerator fit `int` -- the enum type itself is
                // `unsigned int` there (matching gcc-16/clang), but
                // C17/C23 6.7.2.2p3 still types each enumerator identifier
                // `int`, not the enum's own compatible type.
                EnumConstant *open_ec = NULL;
                if (type_agg(sc->enum_ty)->enum_in_body) {
                    for (open_ec = type_agg(sc->enum_ty)->enum_constants;
                         open_ec; open_ec = open_ec->next)
                        if (!strncmp(open_ec->name, tok->loc, tok->len) &&
                            !open_ec->name[tok->len])
                            break;
                }
                if (open_ec && open_ec->body_ty) {
                    num->ty = open_ec->body_ty;
                } else if (sc->enum_ty->enum_members_are_int) {
                    num->ty             = ty_int;
                    num->enum_source_ty = sc->enum_ty; // see ast.h
                } else {
                    num->ty = sc->enum_ty;
                }
                // A reference to an EARLIER enumerator of an enum whose body
                // is still being parsed sees that enum's Type before the
                // underlying-type selection (end of
                // enum_specifier) has widened it past the default `int` --
                // so `enum { A = 1ULL<<40, B = 1ULL<<2, ALL = A|B }` typed
                // the `A` reference `int`, usual_arith_conv() then folded
                // `A|B` in `int`, and eval2()'s ND_CAST arm truncated `A` to
                // 0 (ALL == 4, not 1099511627780 -- gcc-16/clang, C17/C23).
                // Never hand out an ND_NUM whose value doesn't fit its type:
                // widen the node to one that holds sc->enum_val. A no-op
                // once the enum is finalized (its own size then fits every
                // member) and for every enum whose members fit `int`.
                if (num->ty && is_integer(num->ty) && num->ty->size < 8) {
                    int64_t v = sc->enum_val;
                    if (num->ty->is_unsigned) {
                        if ((uint64_t)v > 0xFFFFFFFFULL)
                            num->ty = v < 0 ? ty_long : ty_ulong;
                    } else if (v < INT32_MIN || v > INT32_MAX) {
                        num->ty = ty_long;
                    }
                }
                // propagate layout provenance from the enumerator's
                // own `= sizeof(T)` (see VarScope.enum_layout_ty's own
                // comment) so this USE, not just the enum body, flows
                // through ND_NUM re-materialization in
                // serialize_expr -- without this the body would print
                // "N = sizeof(struct statfs)" while every reference to N
                // printed the guest-folded literal.
                if (sc->enum_layout_ty) {
                    NodeMisc *misc        = node_misc_mut(vm, num);
                    misc->layout_ty       = sc->enum_layout_ty;
                    misc->layout_is_align = sc->enum_layout_is_align;
                }
                return num;
            }
        }

        // Check if this is a macro call. When parsing macro bytecode itself,
        // keep calls as ordinary C function calls so macros can call each
        // other directly.
        if (!vm->compiler.comptime.in_macro_mode && equal(tok->next, "(")) {
            MacroFn *pm = find_macro_fn(vm, tok);
            if (pm) {
                // Create ND_MACRO_CALL node
                Token *macro_tok = tok;
                tok              = tok->next->next; // Skip identifier and '('

                // Parse arguments
                Node  head      = {};
                Node *cur       = &head;
                int   arg_count = 0;

                while (!equal(tok, ")")) {
                    if (cur != &head)
                        tok = skip(vm, tok, ",");
                    cc_reject_keyed_arg(vm, tok,
                                        "keyed arguments do not apply to a "
                                        "comptime function");
                    Node *arg = assign(vm, &tok, tok);
                    cur = cur->next = arg;
                    arg_count++;
                }
                cc_check_macro_arity(vm, pm, macro_tok, arg_count);
                *rest = tok->next; // Skip ')'
                return cc_new_macro_call(vm, pm, macro_tok, head.next,
                                         arg_count);
            }
        }

        if (equal(tok->next, "(")) {
            // implicit function declaration was removed from the
            // language in C99 (ISO C99 6.5.2.2p1's constraint requires a
            // visible declaration) and every real host compiler treats it as
            // an error at C99 and later -- verified against both Apple
            // clang and gcc-16, which additionally still tolerates it (as a
            // warning) at -std=c89/gnu89. CCCC used to accept it silently at
            // every standard, including its own C23 default: the call
            // compiled fine on the VM (an implicit call resolves as an FFI
            // symbol at codegen with no declaration needed at all -- see
            // find_ffi_function()/ffi_index_for_callee(), src/codegen_
            // regalloc.c), but a native build intentionally never emits a
            // prototype for the guessed `int f(...)` signature (see the
            // obj->is_implicit skip in cc_serialize_program(), src/
            // serialize_program.c) since it could conflict with a real one
            // from a replayed header -- so the generated C referenced an
            // undeclared function and the host compiler rejected it. Under
            // a native build the same divergence exists even at --std=c89: the
            // synthesized signature is still never emitted, so the host
            // compiler still fails, just with cccc's own message.
            // CBMC declares its own functions, such as __CPROVER_assume.
            bool cprover = vm->compiler.emit_cbmc && tok->len > 10 &&
                           !strncmp(tok->loc, "__CPROVER_", 10);
            if (!cprover && (vm->compiler.c_std >= CCCC_STD_C99 ||
                             vm->compiler.native_mode)) {
                char *msg = arena_format(
                    vm,
                    "call to undeclared function '%.*s'; ISO C99 and later "
                    "do not support implicit function declarations (add a "
                    "declaration, #include the header that declares it, or "
                    "compile with --std=c89)",
                    tok->len, tok->loc);
                if (vm->collect_errors &&
                    error_tok_recover(vm, tok, "%s", msg)) {
                    Node *node = new_var_node(vm, &vm->compiler.error_var, tok);
                    node->ty   = ty_error;
                    // Recovery: skip the whole call expression (balanced
                    // parens), not just the identifier, so the caller's
                    // token stream stays in sync with the source -- the
                    // args were never parsed since we bailed out before
                    // committing to a real call node.
                    Token *p     = tok->next; // the '('
                    int    depth = 0;
                    do {
                        if (equal(p, "("))
                            depth++;
                        else if (equal(p, ")"))
                            depth--;
                        p = p->next;
                    } while (p->kind != TK_EOF && depth > 0);
                    *rest = p;
                    return node;
                }
                error_tok(vm, tok, "%s", msg);
            }

            if (!cprover)
                warn_tok(vm, tok, CCCC_WARN_IMPLICIT_FUNCTION_DECLARATION,
                         "implicit declaration of function '%.*s'", tok->len,
                         tok->loc);

            Obj *fn = new_implicit_function(vm, tok);
            mark_function_referenced(vm, fn);
            return new_var_node(vm, fn, tok);
        }

        char *msg;
        if (vm->compiler.comptime.in_macro_mode &&
            cc_is_dropped_comptime_global(vm, tok->loc, tok->len)) {
            // an initialized global that the demand-driven declaration
            // index (src/cccc/macros.c) declined to splice in -- either
            // its initializer isn't a self-contained constant, or it isn't
            // declared in the primary source file.
            msg = arena_format(
                vm,
                "undefined variable '%.*s' (it is an initialized global in "
                "the runtime translation unit; only constant-initialized "
                "globals declared directly in the main source file are "
                "forwarded to comptime bodies -- mark it [[cccc::comptime]] "
                "or route its value through a #define)",
                tok->len, tok->loc);
        } else if (hid_macro_program_global) {
            // see the guard's own comment above.
            msg = arena_format(
                vm,
                "undefined variable '%.*s' (this comptime body already read "
                "the runtime translation unit's '%.*s', so only the "
                "comptime program's own copy -- with storage in the "
                "comptime program's own data segment -- is in scope here; "
                "a Quote() template cannot reference a runtime global by "
                "name, because file-scope comptime generation runs before "
                "the runtime translation unit is parsed)",
                tok->len, tok->loc, tok->len, tok->loc);
        } else if (tok == vm->compiler.type_name_candidate) {
            error_tok(vm, tok, "unknown type name '%.*s'", tok->len, tok->loc);
        } else {
            msg = arena_format(vm, "undefined variable '%.*s'", tok->len,
                               tok->loc);
        }

        // Try error recovery if enabled
        if (vm->collect_errors && error_tok_recover(vm, tok, "%s", msg)) {
            // Return error placeholder node instead of aborting
            Node *node = new_var_node(vm, &vm->compiler.error_var, tok);
            node->ty   = ty_error;
            return node;
        }

        error_tok(vm, tok, "%s", msg);
    }

    if (tok->kind == TK_STR) {
        Obj *var = new_string_literal(vm, tok_lit(tok)->str, tok_lit(tok)->ty);
        *rest    = tok->next;
        return new_var_node(vm, var, tok);
    }

    if (tok->kind == TK_NUM) {
        Node *node;
        if (vm->debug_vm)
            printf("  primary: TK_NUM tok->ty kind=%d, is_flonum=%d\n",
                   tok_lit(tok)->ty ? tok_lit(tok)->ty->kind : -1, is_flonum(tok_lit(tok)->ty));

        if (is_flonum(tok_lit(tok)->ty) || is_float16(tok_lit(tok)->ty)) {
            node       = new_node(vm, ND_NUM, tok);
            node_lit_mut(vm, node)->fval = tok_lit(tok)->fval;
            if (vm->debug_vm)
                printf("  primary: created flonum node, fval=%Lf\n",
                       node_lit(node)->fval);
        } else if (is_decimal(tok_lit(tok)->ty)) {
            // _Decimal32/64/128 literal: node->fval stays 0.0 (never
            // populated for these -- see tokenize.c); node->dec_digits below
            // is the sole source of truth, printed as written.
            node = new_node(vm, ND_NUM, tok);
        } else {
            node = new_num(vm, tok_lit(tok)->val, tok);
            if (vm->debug_vm)
                printf("  primary: created int node, val=%lld\n", node->val);
        }

        node->ty          = tok_lit(tok)->ty;
        if (tok_lit(tok)->wide_digits || tok_lit(tok)->dec_digits) {
            NodeLit *lit     = node_lit_mut(vm, node);
            lit->wide_digits = tok_lit(tok)->wide_digits;
            lit->wide_base   = tok_lit(tok)->wide_base;
            lit->dec_digits  = tok_lit(tok)->dec_digits;
        }
        if (vm->debug_vm)
            printf(" primary: set node->ty to tok->ty, kind=%d\n",
                   node->ty ? node->ty->kind : -1);

        *rest = tok->next;
        return node;
    }

    // Recovery skips the bad token; there is nothing past the end to resume at.
    if (vm->collect_errors && tok->kind != TK_EOF &&
        error_tok_recover(vm, tok, "expected an expression, found '%.*s'",
                          tok->len, tok->loc)) {
        // Skip the invalid token and return error placeholder
        *rest      = tok->next;
        Node *node = new_node(vm, ND_NUM, tok);
        node->ty   = ty_int;
        node->val  = 0;
        return node;
    }

    if (tok->kind == TK_EOF)
        error_tok(vm, tok, "expected an expression, found end of input");
    error_tok(vm, tok, "expected an expression, found '%.*s'", tok->len,
              tok->loc);
    return NULL;
}
