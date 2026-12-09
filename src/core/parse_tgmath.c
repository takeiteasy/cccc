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

// __builtin_tgmath(fn..., arg...): GCC's type-generic call. The parameters
// whose types differ between the functions pick the one that is called.

#include "./parse_internal.h"

static int count_params(Type *fn_ty) {
    int n = 0;
    for (Type *p = fn_ty->params; p; p = p->next)
        n++;
    return n;
}

static Type *param_at(Type *fn_ty, int i) {
    Type *p = fn_ty->params;
    while (i--)
        p = p->next;
    return p;
}

static bool is_generic_param(Node *fns, int i) {
    Type *first = param_at(call_fn_type(fns), i);
    for (Node *fn = fns->next; fn; fn = fn->next)
        if (!is_compatible(first, param_at(call_fn_type(fn), i)))
            return true;
    return false;
}

// 0 for a type no binary floating function takes. An integer counts as double.
static int real_rank(Type *ty) {
    if (is_float16(ty) || ty->kind == TY_FLOAT)
        return 1;
    if (ty->kind == TY_DOUBLE || is_integer(ty))
        return 2;
    return ty->kind == TY_LDOUBLE ? 3 : 0;
}

static Node *select_function(VirtualMachine *vm, Node *fns, Node *args,
                             Token *tok) {
    int  rank = 0, first_generic = -1, i = 0;
    bool complex = false;
    for (Node *a = args; a; a = a->next, i++) {
        if (!is_generic_param(fns, i))
            continue;
        if (first_generic < 0)
            first_generic = i;
        bool  is_cplx = a->ty->kind == TY_COMPLEX;
        int   r       = real_rank(is_cplx ? a->ty->base : a->ty);
        if (!r)
            error_tok(vm, a->tok,
                      "argument %d of a type-generic function is not a binary "
                      "floating or integer number",
                      i + 1);
        complex |= is_cplx;
        if (r > rank)
            rank = r;
    }

    // Real arguments to complex-only functions (creal) are converted.
    bool has_real = false;
    for (Node *fn = fns; fn; fn = fn->next)
        has_real |= param_at(call_fn_type(fn), first_generic)->kind !=
                    TY_COMPLEX;
    bool want_complex = complex || !has_real;
    for (Node *fn = fns; fn; fn = fn->next) {
        Type *p       = param_at(call_fn_type(fn), first_generic);
        bool  is_cplx = p->kind == TY_COMPLEX;
        if (is_cplx == want_complex &&
            real_rank(is_cplx ? p->base : p) == rank)
            return fn;
    }

    // Narrowing functions (fadd) share one return type and take the next type
    // up from the argument's.
    bool same_return = true;
    for (Node *fn = fns->next; fn; fn = fn->next)
        same_return &= is_compatible(call_fn_type(fns)->return_ty,
                                     call_fn_type(fn)->return_ty);
    if (same_return && !complex) {
        Node *best = NULL;
        int   best_rank = 0;
        for (Node *fn = fns; fn; fn = fn->next) {
            Type *p = param_at(call_fn_type(fn), first_generic);
            int   r = p->kind == TY_COMPLEX ? 0 : real_rank(p);
            if (r > rank && (!best || r < best_rank)) {
                best      = fn;
                best_rank = r;
            }
        }
        if (best)
            return best;
    }
    error_tok(vm, tok, "no type-generic function takes a %sargument of this type",
              complex ? "complex " : "");
    return NULL;
}

static Node *resolve_call(VirtualMachine *vm, Node *fns, Node *args, Token *tok,
                          bool ret_buffer) {
    Node *fn = select_function(vm, fns, args, tok);
    fn->next = NULL;

    CallCheck cc;
    call_check_begin(&cc, call_fn_type(fn));
    Node head = {}, *cur = &head;
    for (Node *a = args, *next; a; a = next) {
        next    = a->next;
        a->next = NULL;
        Node *arg = call_check_arg(vm, &cc, a, tok);
        if (arg)
            cur = cur->next = arg;
    }
    return call_finish(vm, fn, call_fn_type(fn), head.next, tok, false,
                       ret_buffer);
}

Node *cc_retype_tgmath(VirtualMachine *vm, Node *call) {
    Node *out = resolve_call(vm, node_misc(call)->tgmath_fns, call->args,
                             call->tok, false);
    add_type(vm, out);
    out->next = call->next;
    return out;
}

Node *parse_builtin_tgmath(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = skip(vm, tok->next, "(");
    Node head = {}, *cur = &head;
    int  total = 0;
    while (!equal(tok, ")")) {
        if (total++)
            tok = skip(vm, tok, ",");
        Node *e = assign(vm, &tok, tok);
        add_type(vm, e);
        cur = cur->next = e;
    }
    *rest = skip(vm, tok, ")");

    Node *fns = head.next;
    if (fns)
        cc_reject_dependent(vm, fns);
    Type *first = fns ? call_fn_type(fns) : NULL;
    int   nargs = first ? count_params(first) : 0;
    int   nfns  = total - nargs;
    if (!nargs || nfns < 2)
        error_tok(vm, start,
                  "__builtin_tgmath needs two or more functions followed by "
                  "their arguments");

    Node *last = fns, *fn = fns;
    for (int i = 0; i < nfns; i++, last = fn, fn = fn->next) {
        cc_reject_dependent(vm, fn);
        Type *ty = call_fn_type(fn);
        if (!ty || ty->is_variadic || count_params(ty) != nargs)
            error_tok(vm, fn->tok,
                      "__builtin_tgmath functions must take the same number of "
                      "parameters");
    }
    Node *args = fn;
    last->next = NULL;

    bool pending = false, same_return = true, generic = false;
    int  i = 0;
    for (Node *a = args; a; a = a->next, i++) {
        if (!is_generic_param(fns, i))
            continue;
        generic = true;
        pending |= is_dependent(a->ty);
    }
    if (!generic)
        error_tok(vm, start, "__builtin_tgmath functions do not differ in any "
                             "parameter");
    if (!pending)
        return resolve_call(vm, fns, args, start,
                            vm->compiler.current_fn != NULL);

    for (fn = fns->next; fn; fn = fn->next)
        same_return &=
            is_compatible(first->return_ty, call_fn_type(fn)->return_ty);
    // A placeholder call until the comptime calls expand.
    Node *node    = new_unary(vm, ND_FUNCALL, new_var_node(vm, fns->var, start),
                              start);
    node->func_ty = first;
    node->ty      = same_return ? first->return_ty : ty_comptime;
    node->args    = args;
    add_type(vm, node->lhs);
    node_misc_mut(vm, node)->tgmath_fns = fns;
    return node;
}
