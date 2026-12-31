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

// Expression grammar: the full C precedence chain from expr() down through
// cast(), plus constant-expression evaluation helpers (eval_double) and
// pointer arithmetic (new_add/new_sub).

#include "parse_internal.h"
#include "host.h"

// expr = assign ("," expr)?
Node *expr(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = assign(vm, &tok, tok);

    if (equal(tok, ",")) {
        Node *comma =
            new_binary(vm, ND_COMMA, node, expr(vm, rest, tok->next), tok);
        comma->is_user_comma = true;
        return comma;
    }

    *rest = tok;
    return node;
}

static double fold_real(VirtualMachine *vm, Node *node) {
    cc_stack_check(vm, node->tok);
    add_type(vm, node);

    // _Decimal32/64/128: node->fval is never populated for these -- the
    // ND_NUM case below would otherwise silently return 0.0 for any decimal
    // constant expression. Decimals are not folded; they are lowered as
    // written.
    if (is_decimal(node->ty))
        error_tok(vm, node->tok, "not a compile-time constant");

    if (is_integer(node->ty)) {
        if (node->ty->is_unsigned)
            return (unsigned long long)eval(vm, node);
        return eval(vm, node);
    }

    switch (node->kind) {
        case ND_ADD:
            return eval_double(vm, node->lhs) + eval_double(vm, node->rhs);
        case ND_SUB:
            return eval_double(vm, node->lhs) - eval_double(vm, node->rhs);
        case ND_MUL:
            return eval_double(vm, node->lhs) * eval_double(vm, node->rhs);
        case ND_DIV:
            return eval_double(vm, node->lhs) / eval_double(vm, node->rhs);
        case ND_NEG:
            return -eval_double(vm, node->lhs);
        case ND_COND:
            return eval_double(vm, node_ctl(node)->cond)
                       ? eval_double(vm, node_ctl(node)->then)
                       : eval_double(vm, node_ctl(node)->els);
        case ND_COMMA:
            require_const_comma_lhs(vm, node);
            return eval_double(vm, node->rhs);
        case ND_CAST:
            // route through eval_double unconditionally, even for an
            // integer operand -- its is_integer() head above applies the
            // correct unsigned widening (unsigned long long, not a bare
            // "eval()" whose int64_t return implicitly sign-converts to
            // double and loses the operand's unsignedness for values >= 2^63).
            return eval_double(vm, node->lhs);
        case ND_VAR:
        case ND_MEMBER: {
            Node *expr = constexpr_expr_for_node(node);
            if (!expr)
                error_tok(vm, node->tok, "not a compile-time constant");
            return eval_double(vm, expr);
        }
        case ND_COMPLEX: {
            // creal/cimag of a constant complex expression reached in
            // a *real* constant-expression context (`static double d =
            // creal(I);`, `_Static_assert(cimag(...) == ...)`). val 1 =
            // creal, 2 = cimag; val 0 (construction) and 3 (conj) yield a
            // complex value and never a real one here.
            if (node->val != 1 && node->val != 2)
                error_tok(vm, node->tok, "not a compile-time constant");
            double cre = 0, cim = 0;
            eval_complex(vm, node->lhs, &cre, &cim);
            return node->val == 1 ? cre : cim;
        }
        case ND_NUM:
            return node_lit(node)->fval;
        default:
            error_tok(vm, node->tok, "not a compile-time constant");
            return 0;
    }
}

// `value` as an object of the real type `ty` holds it.
double round_to_real_type(Type *ty, double value) {
    return ty->kind == TY_FLOAT ? (double)(float)value
           : is_float16(ty)
               ? cccc_f16_to_double(cccc_f16_from_double(value))
               : value;
}

double eval_double(VirtualMachine *vm, Node *node) {
    double value = fold_real(vm, node);
    return round_to_real_type(node->ty, value);
}

// compile-time fold of a _Complex constant expression. Mirrors
// eval_double's node-kind table, but carries both parts. The arithmetic here
// is deliberately bit-for-bit identical to gen_complex_expr()
// (src/core/codegen_addr.c) -- the VM's own runtime complex path -- so a global
// initializer folded here and the same expression evaluated in a local agree
// exactly. gen_complex_expr uses the naive textbook formulas (no Smith
// scaling); so does this.
void eval_complex(VirtualMachine *vm, Node *node, double *re, double *im) {
    cc_stack_check(vm, node->tok);
    add_type(vm, node);

    // A real operand undergoes the usual real->complex conversion: (r, 0).
    // This also covers ND_CAST of a real to a complex type without the arm
    // below needing to special-case it.
    if (!is_complex(node->ty)) {
        *re = eval_double(vm, node);
        *im = 0.0;
        return;
    }

    bool is_f32 = node->ty->base && node->ty->base->kind == TY_FLOAT;

    switch (node->kind) {
        case ND_COMPLEX:
            if (node->val == 0) {
                // Construction: lhs = real, rhs = imaginary (add_type has
                // already cast both to the element type).
                *re = eval_double(vm, node->lhs);
                *im = eval_double(vm, node->rhs);
            } else if (node->val == 3) {
                // conj: negate the imaginary part.
                eval_complex(vm, node->lhs, re, im);
                *im = -*im;
            } else {
                // creal/cimag never carry a complex type themselves.
                error_tok(vm, node->tok, "not a compile-time constant");
            }
            break;
        case ND_ADD: {
            double lr, li, rr, ri;
            eval_complex(vm, node->lhs, &lr, &li);
            eval_complex(vm, node->rhs, &rr, &ri);
            *re = lr + rr;
            *im = li + ri;
            break;
        }
        case ND_SUB: {
            double lr, li, rr, ri;
            eval_complex(vm, node->lhs, &lr, &li);
            eval_complex(vm, node->rhs, &rr, &ri);
            *re = lr - rr;
            *im = li - ri;
            break;
        }
        case ND_MUL: {
            // gen_complex_expr ND_MUL: (ac - bd, ad + bc).
            double a, b, c, d;
            eval_complex(vm, node->lhs, &a, &b);
            eval_complex(vm, node->rhs, &c, &d);
            *re = a * c - b * d;
            *im = a * d + b * c;
            break;
        }
        case ND_DIV: {
            // gen_complex_expr ND_DIV: denom = c*c + d*d;
            //   re = (a*c + b*d) / denom;  im = (b*c - a*d) / denom.
            double a, b, c, d;
            eval_complex(vm, node->lhs, &a, &b);
            eval_complex(vm, node->rhs, &c, &d);
            double denom = c * c + d * d;
            *re          = (a * c + b * d) / denom;
            *im          = (b * c - a * d) / denom;
            break;
        }
        case ND_NEG:
            eval_complex(vm, node->lhs, re, im);
            *re = -*re;
            *im = -*im;
            break;
        case ND_COND:
            if (eval_truthy(vm, node_ctl(node)->cond))
                eval_complex(vm, node_ctl(node)->then, re, im);
            else
                eval_complex(vm, node_ctl(node)->els, re, im);
            break;
        case ND_COMMA:
            require_const_comma_lhs(vm, node);
            eval_complex(vm, node->rhs, re, im);
            break;
        case ND_CAST:
            // A complex->complex cast (element-type change); the real->complex
            // case was handled by the !is_complex head above.
            eval_complex(vm, node->lhs, re, im);
            break;
        case ND_VAR:
        case ND_MEMBER: {
            Node *expr = constexpr_expr_for_node(node);
            if (!expr)
                error_tok(vm, node->tok, "not a compile-time constant");
            eval_complex(vm, expr, re, im);
            break;
        }
        default:
            error_tok(vm, node->tok, "not a compile-time constant");
            return;
    }

    // Element type `float`: round both parts to single precision, matching
    // gen_complex_expr's emit_fround_f32 after each op. Idempotent for the
    // arms (NEG/conj) where the runtime path skips the explicit round.
    if (is_f32) {
        *re = (float)*re;
        *im = (float)*im;
    }
}

static void reject_atomic_update(VirtualMachine *vm, Token *tok) {
    error_tok(vm, tok,
              "an overloaded operator cannot update an _Atomic struct "
              "atomically; load it, change the copy and store that");
}

// Convert op= operators to expressions containing an assignment.
//
// A plain variable `A op= B` is converted to `A = A op B`. Otherwise
// `A op= C` is converted to ``tmp = &A, *tmp = *tmp op B`, and a member
// `A.x op= C` to `tmp = &A, (*tmp).x = (*tmp).x op C` to handle assignments
// to bitfields.
// `A op= B` where op is an overloaded operator (binary is the call): A = op(A,
// B), with A evaluated once.
static Node *overloaded_assign(VirtualMachine *vm, Node *call, bool yield_old) {
    Token *tok  = call->tok;
    Node *first = call->args;
    Node *addr  = first;
    while (addr->kind == ND_CAST)
        addr = addr->lhs;
    if (addr->kind == ND_COMMA && addr->lhs->rhs->kind == ND_CAST &&
        addr->lhs->rhs->lhs->ty->is_atomic)
        reject_atomic_update(vm, tok);
    bool  by_addr = addr->kind == ND_ADDR;
    Node *lv      = by_addr ? addr->lhs : addr;
    add_type(vm, lv);
    if (lv->ty->is_atomic)
        reject_atomic_update(vm, tok);
    if (addr->kind == ND_COMMA) // addr_of_operand's copy of an rvalue
        error_tok(vm, tok, "expression is not assignable");
    reject_rvalue(vm, lv, "expression is not assignable");
    if (!is_compatible(unqualified(vm, call->ty), unqualified(vm, lv->ty)))
        error_tok(vm, tok,
                  "the operator returns a different type than the left "
                  "operand, so it cannot be used with an assignment");

    Obj  *p   = new_lvar(vm, "", 0, pointer_to(vm, lv->ty));
    Node *arg = new_var_node(vm, p, tok);
    if (!by_addr)
        arg = new_unary(vm, ND_DEREF, arg, tok);
    arg         = new_cast(vm, arg, first->ty);
    arg->next   = first->next;
    call->args  = arg;
    Node *set   = new_binary(vm, ND_ASSIGN, new_var_node(vm, p, tok),
                             new_unary(vm, ND_ADDR, lv, tok), tok);
    Node *store = new_binary(
        vm, ND_ASSIGN, new_unary(vm, ND_DEREF, new_var_node(vm, p, tok), tok),
        call, tok);
    if (!yield_old)
        return new_binary(vm, ND_COMMA, set, store, tok);

    // a++: the value before the store, read through p so `a` is evaluated once.
    Obj  *old   = new_lvar(vm, "", 0, unqualified(vm, lv->ty));
    Node *save  = new_binary(
        vm, ND_ASSIGN, new_var_node(vm, old, tok),
        new_unary(vm, ND_DEREF, new_var_node(vm, p, tok), tok), tok);
    Node *seq = new_binary(vm, ND_COMMA, set, save, tok);
    seq       = new_binary(vm, ND_COMMA, seq, store, tok);
    return new_cast(vm,
                    new_binary(vm, ND_COMMA, seq, new_var_node(vm, old, tok),
                               tok),
                    unqualified(vm, lv->ty));
}

// The operation of `binary` on other operands of the same types.
static Node *same_op_with(VirtualMachine *vm, Node *binary, Node *lhs,
                          Node *rhs) {
    Node *node = new_binary(vm, binary->kind, lhs, rhs, binary->tok);
    if (binary->kind == ND_VECTOR_OP) {
        // add_type stops at a node that has a type.
        add_type(vm, lhs);
        add_type(vm, rhs);
        node->val = binary->val;
        node->ty  = binary->ty;
    }
    return node;
}

static Node *same_op(VirtualMachine *vm, Node *binary, Node *lhs) {
    return same_op_with(vm, binary, lhs, binary->rhs);
}

static Node *to_assign_impl(VirtualMachine *vm, Node *binary, bool yield_old) {
    if (binary->kind == ND_COMMA && binary->is_operator_seq) {
        // overloaded_assign evaluates the left operand itself, once.
        Node *call  = binary->rhs;
        Node *first = call->args;
        Node *orig  = new_cast(vm, binary->lhs->rhs, first->ty);
        orig->next  = first->next;
        call->args  = orig;
        binary      = call;
    }
    if (binary->kind == ND_FUNCALL)
        return overloaded_assign(vm, binary, yield_old);
    add_type(vm, binary->lhs);
    add_type(vm, binary->rhs);
    Token *tok = binary->tok;

    // cc_member_ref's three error-recovery paths (called from
    // postfix() to build binary->lhs before we ever get here) return a bare
    // `new_node(vm, ND_MEMBER, tok)` with lhs left NULL and ty = ty_error --
    // a placeholder standing in for "member access on something that
    // already failed to typecheck", not a real member node. The `A.x op= C`
    // branch just below unconditionally reads `binary->lhs->lhs->ty`,
    // which SEGVs on that placeholder (verified via ASan: NULL+0x10) instead
    // of surfacing whatever diagnostic error_tok_recover already queued --
    // turning a compile error into an unexplained crash. Propagate the
    // error type instead of descending into the ND_MEMBER branch.
    if (is_error_type(binary->lhs->ty) || is_error_type(binary->rhs->ty)) {
        Node *err_node = new_node(vm, ND_MEMBER, tok);
        err_node->ty   = ty_error;
        return err_node;
    }

    // If A is an atomic type (a member too: an atomic bit-field is invalid C),
    // convert `A op= B` to
    //
    // ({
    //   T1 *addr = &A; T2 val = (B); T1 old = *addr; T1 new;
    //   do {
    //    new = old op val;
    //   } while (!atomic_compare_exchange_strong(addr, &old, new));
    //   new;
    // })
    cc_reject_dependent(vm, binary->lhs);
    if (binary->kind == ND_VECTOR_OP && !binary->lhs->ty->is_vector)
        error_tok(vm, tok,
                  "incompatible types when assigning to type '%s' from type "
                  "'%s'",
                  cc_type_spelling(vm, binary->lhs->lhs->ty),
                  cc_type_spelling(vm, binary->ty));
    if (binary->lhs->ty->is_atomic) {
        cc_reject_dependent(vm, binary->rhs);
        Node  head = {};
        Node *cur  = &head;

        Obj  *addr = new_lvar(vm, "", 0, pointer_to(vm, binary->lhs->ty));
        Type *held = binary->lhs->ty;
        if (!atomic_in_register(held))
            held = unqualified(vm, held);
        Obj  *val  = new_lvar(vm, "", 0, binary->rhs->ty);
        Obj  *old  = new_lvar(vm, "", 0, held);
        Obj  *new  = new_lvar(vm, "", 0, held);

        Node *lhs_addr                = new_unary(vm, ND_ADDR, binary->lhs, tok);
        lhs_addr->rmw_addr_feeds_temp = true;
        cur = cur->next = new_unary(
            vm, ND_EXPR_STMT,
            new_binary(vm, ND_ASSIGN, new_var_node(vm, addr, tok), lhs_addr,
                       tok),
            tok);

        cur = cur->next =
            new_unary(vm, ND_EXPR_STMT,
                      new_binary(vm, ND_ASSIGN, new_var_node(vm, val, tok),
                                 binary->rhs, tok),
                      tok);

        Node *load = new_unary(vm, ND_DEREF, new_var_node(vm, addr, tok), tok);
        node_chk_mut(vm, load)->rmw_lvalue = binary->lhs;
        cur = cur->next                    = new_unary(
            vm, ND_EXPR_STMT,
            new_binary(vm, ND_ASSIGN, new_var_node(vm, old, tok), load, tok),
            tok);

        Node *loop       = new_node(vm, ND_DO, tok);
        node_ctl_mut(vm, loop)->brk_label  = new_unique_name(vm);
        node_ctl_mut(vm, loop)->cont_label = new_unique_name(vm);

        Node *body =
            new_binary(vm, ND_ASSIGN, new_var_node(vm, new, tok),
                       same_op_with(vm, binary, new_var_node(vm, old, tok),
                                    new_var_node(vm, val, tok)),
                       tok);

        node_ctl_mut(vm, loop)->then = new_node(vm, ND_BLOCK, tok);
        node_ctl(loop)->then->body   = new_unary(vm, ND_EXPR_STMT, body, tok);

        Node *cas        = new_node(vm, ND_CAS, tok);
        node_atom_mut(vm, cas)->cas_addr = new_var_node(vm, addr, tok);
        node_chk_mut(vm, node_atom(cas)->cas_addr)->rmw_lvalue = binary->lhs;
        node_atom_mut(vm, cas)->cas_old =
            new_unary(vm, ND_ADDR, new_var_node(vm, old, tok), tok);
        node_atom_mut(vm, cas)->cas_new = new_var_node(vm, new, tok);
        node_ctl_mut(vm, loop)->cond    = new_unary(vm, ND_NOT, cas, tok);

        cur = cur->next = loop;
        // The result goes through a plain-typed temporary: Apple clang
        // rejects assigning an `_Atomic T` statement-expression result to a
        // plain T. A successful CAS leaves `old` holding the replaced value.
        Obj *res = new_lvar(vm, "", 0, unqualified(vm, held));
        cur = cur->next = new_unary(
            vm, ND_EXPR_STMT,
            new_binary(vm, ND_ASSIGN, new_var_node(vm, res, tok),
                       new_var_node(vm, yield_old ? old : new, tok), tok),
            tok);
        cur = cur->next =
            new_unary(vm, ND_EXPR_STMT, new_var_node(vm, res, tok), tok);

        Node *node          = new_node(vm, ND_STMT_EXPR, tok);
        node->body          = head.next;
        node->is_atomic_rmw = true;
        // + - & | ^ on an integer operand are one host fetch-and-op builtin
        // under a native build; the serializer still gates on the operand type.
        // A pointer's operand is already scaled to bytes, as GCC's builtin
        // takes it.
        if ((binary->kind == ND_ADD || binary->kind == ND_SUB ||
             binary->kind == ND_BITAND || binary->kind == ND_BITOR ||
             binary->kind == ND_BITXOR) &&
            is_integer(binary->rhs->ty) && binary->rhs->ty->kind != TY_BITINT) {
            node->atomic_fetch_op  = binary->kind;
            node->atomic_fetch_old = yield_old;
        }
        return node;
    }

    // A plain variable needs no address temporary: `A = A op B`.
    if (binary->lhs->kind == ND_VAR) {
        Obj *var = binary->lhs->var;
        return new_binary(vm, ND_ASSIGN, new_var_node(vm, var, tok),
                          same_op(vm, binary, new_var_node(vm, var, tok)),
                          tok);
    }

    // Convert `A.x op= C` to `tmp = &A, (*tmp).x = (*tmp).x op C`.
    if (binary->lhs->kind == ND_MEMBER) {
        Obj  *var = new_lvar(vm, "", 0, pointer_to(vm, binary->lhs->lhs->ty));

        Node *member_addr = new_unary(vm, ND_ADDR, binary->lhs->lhs, tok);
        member_addr->rmw_addr_feeds_temp = true;
        Node *expr1 = new_binary(vm, ND_ASSIGN, new_var_node(vm, var, tok),
                                 member_addr, tok);

        Node *expr2 = new_unary(
            vm, ND_MEMBER,
            new_unary(vm, ND_DEREF, new_var_node(vm, var, tok), tok), tok);
        expr2->member          = binary->lhs->member;
        node_chk_mut(vm, expr2->lhs)->rmw_lvalue = binary->lhs->lhs;

        Node *expr3            = new_unary(
            vm, ND_MEMBER,
            new_unary(vm, ND_DEREF, new_var_node(vm, var, tok), tok), tok);
        expr3->member          = binary->lhs->member;
        node_chk_mut(vm, expr3->lhs)->rmw_lvalue = binary->lhs->lhs;

        Node *expr4            = new_binary(
            vm, ND_ASSIGN, expr2,
            same_op(vm, binary, expr3), tok);

        return new_binary(vm, ND_COMMA, expr1, expr4, tok);
    }

    // Convert `A op= B` to ``tmp = &A, *tmp = *tmp op B`.
    Obj *var = new_lvar(vm, "", 0, pointer_to(vm, binary->lhs->ty));

    Node *addr_of_lhs             = new_unary(vm, ND_ADDR, binary->lhs, tok);
    addr_of_lhs->is_rmw_temp_addr = true;
    addr_of_lhs->rmw_addr_feeds_temp = true;
    Node *expr1 =
        new_binary(vm, ND_ASSIGN, new_var_node(vm, var, tok), addr_of_lhs, tok);

    Node *store_deref =
        new_unary(vm, ND_DEREF, new_var_node(vm, var, tok), tok);

    node_chk_mut(vm, store_deref)->rmw_lvalue = binary->lhs;

    Node *load_deref = new_unary(vm, ND_DEREF, new_var_node(vm, var, tok), tok);
    node_chk_mut(vm, load_deref)->rmw_lvalue = binary->lhs;

    Node *expr2            = new_binary(
        vm, ND_ASSIGN, store_deref,
        same_op(vm, binary, load_deref), tok);

    return new_binary(vm, ND_COMMA, expr1, expr2, tok);
}

Node *to_assign(VirtualMachine *vm, Node *binary) {
    return to_assign_impl(vm, binary, false);
}

// For a postfix `A++`/`A--`: an `_Atomic` operand yields the value it
// replaced (the result is then a ND_STMT_EXPR with is_atomic_rmw), anything
// else is the plain desugar and the caller reconstructs the old value.
Node *to_assign_post(VirtualMachine *vm, Node *binary) {
    return to_assign_impl(vm, binary, true);
}

static Node *binary_op(VirtualMachine *vm, NodeKind kind, const char *sym,
                       Node *lhs, Node *rhs, Token *tok);
static bool is_aggregate(Type *ty);

// assign    = conditional (assign-op assign)?
// assign-op = "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "&=" | "|=" | "^="
//           | "<<=" | ">>="
static bool is_compound_assign(Token *tok) {
    static const char *const ops[] = {
        "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="};
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (equal(tok, ops[i]))
            return true;
    return false;
}

Node *assign(VirtualMachine *vm, Token **rest, Token *tok) {
    cc_stack_check(vm, tok);
    Node *node = conditional(vm, &tok, tok);

    if (equal(tok, "=") || is_compound_assign(tok))
        reject_rvalue(vm, node, "expression is not assignable");

    if (equal(tok, "=")) {
        Node *rhs = assign(vm, rest, tok->next);
        return new_binary(vm, ND_ASSIGN, node, rhs, tok);
    }

    if (equal(tok, "+="))
        return to_assign(vm,
                         new_add(vm, node, assign(vm, rest, tok->next), tok));

    if (equal(tok, "-="))
        return to_assign(vm,
                         new_sub(vm, node, assign(vm, rest, tok->next), tok));

    if (equal(tok, "*="))
        return to_assign(vm, binary_op(vm, ND_MUL, "*", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, "/="))
        return to_assign(vm, binary_op(vm, ND_DIV, "/", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, "%="))
        return to_assign(vm, binary_op(vm, ND_MOD, "%", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, "&="))
        return to_assign(vm, binary_op(vm, ND_BITAND, "&", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, "|="))
        return to_assign(vm, binary_op(vm, ND_BITOR, "|", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, "^="))
        return to_assign(vm, binary_op(vm, ND_BITXOR, "^", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, "<<="))
        return to_assign(vm, binary_op(vm, ND_SHL, "<<", node,
                                       assign(vm, rest, tok->next), tok));

    if (equal(tok, ">>="))
        return to_assign(vm, binary_op(vm, ND_SHR, ">>", node,
                                       assign(vm, rest, tok->next), tok));

    *rest = tok;
    return node;
}

// ---------------------------------------------------------------------------
// User infix operators (parse_operator.c). A C level reaches the one below it
// through that level's gap, which climbs the user operators between the two;
// one sharing a C level is applied by that level's loop.
// ---------------------------------------------------------------------------

typedef Node *ParseLevel(VirtualMachine *vm, Token **rest, Token *tok);

// Applies the user operators from `min` up to but excluding `max` to `lhs`.
static Node *climb(VirtualMachine *vm, Token **rest, Token *tok, Node *lhs,
                   int min, int max, ParseLevel *operand) {
    for (;;) {
        Token             *start = tok, *after;
        const OperatorDef *op    = cc_operator_at(vm, tok, OP_INFIX, &after);
        if (!op || op->level < min || op->level >= max) {
            *rest = tok;
            return lhs;
        }
        Node *rhs = operand(vm, &tok, after);
        for (;;) {
            const OperatorDef *next = cc_operator_at(vm, tok, OP_INFIX, NULL);
            if (!next || next->level >= max)
                break;
            if (next->level > op->level)
                rhs = climb(vm, &tok, tok, rhs, op->level + 1, max, operand);
            else if (next->level == op->level && op->assoc == OP_RIGHT)
                rhs = climb(vm, &tok, tok, rhs, op->level, max, operand);
            else
                break;
        }
        lhs = cc_operator_use(vm, op, lhs, rhs, start);
        const OperatorDef *next = cc_operator_at(vm, tok, OP_INFIX, NULL);
        if (op->assoc == OP_NONASSOC && next && next->level == op->level)
            error_tok(vm, tok, "%s does not associate; parenthesize",
                      next->spelling);
    }
}

static Node *user_gap(VirtualMachine *vm, Token **rest, Token *tok, int lower,
                      int upper, ParseLevel *operand) {
    Node *node = operand(vm, &tok, tok);
    return climb(vm, rest, tok, node, lower + 1, upper, operand);
}

// In a C level's loop: applies an operator joining `LEVEL`, and ends the loop
// at one that binds elsewhere, so no C operator takes part of its spelling.
#define USER_OP_STEP(LEVEL, OPERAND)                                           \
    {                                                                          \
        Token             *after_;                                             \
        const OperatorDef *op_ =                                               \
            cc_operator_at(vm, tok, OP_INFIX, &after_);                        \
        if (op_) {                                                             \
            if (op_->level != (LEVEL)) {                                       \
                *rest = tok;                                                   \
                return node;                                                   \
            }                                                                  \
            Token *op_tok_ = tok;                                              \
            Node  *rhs_    = OPERAND(vm, &tok, after_);                        \
            node = cc_operator_use(vm, op_, node, rhs_, op_tok_);              \
            continue;                                                          \
        }                                                                      \
    }                                                                          \
    (void)0

static Node *logor(VirtualMachine *vm, Token **rest, Token *tok);
static Node *logand(VirtualMachine *vm, Token **rest, Token *tok);
static Node *bitor(VirtualMachine *vm, Token **rest, Token *tok);
static Node *bitxor(VirtualMachine *vm, Token **rest, Token *tok);
static Node *bitand(VirtualMachine *vm, Token **rest, Token *tok);
static Node *equality(VirtualMachine *vm, Token **rest, Token *tok);
static Node *relational(VirtualMachine *vm, Token **rest, Token *tok);
static Node *shift(VirtualMachine *vm, Token **rest, Token *tok);
static Node *add(VirtualMachine *vm, Token **rest, Token *tok);
static Node *mul(VirtualMachine *vm, Token **rest, Token *tok);

static Node *logor_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 0, 30, logor);
}
static Node *logand_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 30, 40, logand);
}
static Node *bitor_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 40, 50, bitor);
}
static Node *bitxor_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 50, 60, bitxor);
}
static Node *bitand_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 60, 70, bitand);
}
static Node *equality_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 70, 80, equality);
}
static Node *relational_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 80, 90, relational);
}
static Node *shift_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 90, 110, shift);
}
static Node *add_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 110, 120, add);
}
static Node *mul_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 120, 130, mul);
}
static Node *cast_gap(VirtualMachine *vm, Token **rest, Token *tok) {
    return user_gap(vm, rest, tok, 130, 1000, cast);
}

static Node *logor(VirtualMachine *vm, Token **rest, Token *tok);

// conditional = logor ("?" expr? ":" conditional)?
Node *conditional(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *cond = logor_gap(vm, &tok, tok);

    if (!equal(tok, "?")) {
        *rest = tok;
        return cond;
    }

    if (equal(tok->next, ":")) {
        add_type(vm, cond);

        // DCE-aware suppression: 1 ?: chk() — `b` is dead when `a` is
        // statically truthy (a ?: b == a ? a : b, so b is only reached when
        // a is falsy). Matches standard-ternary els_dead direction.
        bool elvis_els_dead =
            vm->compiler.saw_diag_attr && static_branch_value(vm, cond) == 1;

        // [GNU] `a ?: b` normally compiles as `tmp = a, tmp ? tmp : b` so
        // `a` is evaluated exactly once even when it has side effects or is
        // expensive to recompute.: when `a` is a plain, cheaply
        // re-readable operand -- ND_VAR/ND_NUM, and not volatile/_Atomic
        // (where two reads could legitimately observe different values) --
        // skip the temp and build `cond ? clone(cond) : b` directly instead.
        // This keeps a *pure* elvis expression side-effect-free per
        // node_has_side_effects(): the temp form's ND_ASSIGN would otherwise
        // always trip that check.
        // Anything else keeps the temp desugar unchanged.
        bool cheap_reread =
            (cond->kind == ND_VAR || cond->kind == ND_NUM) &&
            !(cond->ty && (cond->ty->is_volatile || cond->ty->is_atomic));

        if (cheap_reread) {
            Node *rhs = new_node(vm, ND_COND, tok);
            node_ctl_mut(vm, rhs)->cond = cond;
            node_ctl_mut(vm, rhs)->then = clone_expr_node(vm, cond);
            if (elvis_els_dead)
                vm->compiler.dead_code_depth++;
            node_ctl_mut(vm, rhs)->els = conditional(vm, rest, tok->next->next);
            if (elvis_els_dead)
                vm->compiler.dead_code_depth--;
            return rhs;
        }

        // Compile `a ?: b` as `tmp = a, tmp ? tmp : b`.
        add_type(vm, cond);
        cc_reject_dependent(vm, cond);
        Obj  *var = new_lvar(vm, "", 0, cond->ty);
        Node *lhs =
            new_binary(vm, ND_ASSIGN, new_var_node(vm, var, tok), cond, tok);
        Node *rhs = new_node(vm, ND_COND, tok);
        node_ctl_mut(vm, rhs)->cond = new_var_node(vm, var, tok);
        node_ctl_mut(vm, rhs)->then = new_var_node(vm, var, tok);
        if (elvis_els_dead)
            vm->compiler.dead_code_depth++;
        node_ctl_mut(vm, rhs)->els = conditional(vm, rest, tok->next->next);
        if (elvis_els_dead)
            vm->compiler.dead_code_depth--;
        return new_binary(vm, ND_COMMA, lhs, rhs, tok);
    }

    Node *node = new_node(vm, ND_COND, tok);
    node_ctl_mut(vm, node)->cond = cond;

    // DCE-aware suppression: 0 ? dead() : live() — then branch is dead;
    // 1 ? live() : dead() — else branch is dead.
    int ternary_bv =
        vm->compiler.saw_diag_attr ? static_branch_value(vm, cond) : -1;
    bool then_dead = (ternary_bv == 0), else_dead = (ternary_bv == 1);

    if (then_dead)
        vm->compiler.dead_code_depth++;
    node_ctl_mut(vm, node)->then = expr(vm, &tok, tok->next);
    if (then_dead)
        vm->compiler.dead_code_depth--;

    // Try to recover if ':' is missing
    if (!equal(tok, ":")) {
        if (vm->collect_errors &&
            error_tok_recover(vm, tok, "expected ':' in ternary operator")) {
            // Use 'then' expression as 'else' placeholder
            node_ctl_mut(vm, node)->els = node_ctl(node)->then;
            *rest     = tok;
            return node;
        }
        tok = skip(vm, tok, ":");
    } else {
        tok = tok->next;
    }

    if (else_dead)
        vm->compiler.dead_code_depth++;
    node_ctl_mut(vm, node)->els = conditional(vm, rest, tok);
    if (else_dead)
        vm->compiler.dead_code_depth--;
    return node;
}

static Node *logand(VirtualMachine *vm, Token **rest, Token *tok);

// logor = logand ("||" logand)*
static Node *logor(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = logand_gap(vm, &tok, tok);
    for (;;) {
        USER_OP_STEP(30, logand_gap);
        if (!equal(tok, "||"))
            break;
        Token *start = tok;
        // DCE-aware suppression: true || chk() — RHS is statically dead.
        // static_branch_value handles both Tier-1 (const) and Tier-2
        // (unsigned tautology), matching the if-statement treatment.
        bool rhs_dead =
            vm->compiler.saw_diag_attr && static_branch_value(vm, node) == 1;
        if (rhs_dead)
            vm->compiler.dead_code_depth++;
        Node *rhs = logand_gap(vm, &tok, tok->next);
        if (rhs_dead)
            vm->compiler.dead_code_depth--;
        if (vm->compiler.warnings & CCCC_WARN_LOGICAL_OP) {
            if (is_const_expr(vm, node))
                warn_tok(vm, start, CCCC_WARN_LOGICAL_OP,
                         "left operand of '||' is a constant expression");
            else if (is_const_expr(vm, rhs))
                warn_tok(vm, start, CCCC_WARN_LOGICAL_OP,
                         "right operand of '||' is a constant expression");
        }
        node = new_binary(vm, ND_LOGOR, node, rhs, start);
    }
    *rest = tok;
    return node;
}

static Node *bitor(VirtualMachine *vm, Token **rest, Token *tok);

// logand = bitor ("&&" bitor)*
static Node *logand(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = bitor_gap(vm, &tok, tok);
    for (;;) {
        USER_OP_STEP(40, bitor_gap);
        if (!equal(tok, "&&"))
            break;
        Token *start = tok;
        // DCE-aware suppression: false && chk() — RHS is statically dead.
        bool rhs_dead =
            vm->compiler.saw_diag_attr && static_branch_value(vm, node) == 0;
        if (rhs_dead)
            vm->compiler.dead_code_depth++;
        Node *rhs = bitor_gap(vm, &tok, tok->next);
        if (rhs_dead)
            vm->compiler.dead_code_depth--;
        if (vm->compiler.warnings & CCCC_WARN_LOGICAL_OP) {
            if (is_const_expr(vm, node))
                warn_tok(vm, start, CCCC_WARN_LOGICAL_OP,
                         "left operand of '&&' is a constant expression");
            else if (is_const_expr(vm, rhs))
                warn_tok(vm, start, CCCC_WARN_LOGICAL_OP,
                         "right operand of '&&' is a constant expression");
        }
        node = new_binary(vm, ND_LOGAND, node, rhs, start);
    }
    *rest = tok;
    return node;
}

static Node *bitxor(VirtualMachine *vm, Token **rest, Token *tok);

// bitor = bitxor ("|" bitxor)*
static Node *bitor(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = bitxor_gap(vm, &tok, tok);
    for (;;) {
        USER_OP_STEP(50, bitxor_gap);
        if (!equal(tok, "|"))
            break;
        Token *start = tok;
        node = binary_op(vm, ND_BITOR, "|", node, bitxor_gap(vm, &tok, tok->next),
                         start);
    }
    *rest = tok;
    return node;
}

static Node *bitand(VirtualMachine *vm, Token **rest, Token *tok);

// bitxor = bitand ("^" bitand)*
static Node *bitxor(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = bitand_gap(vm, &tok, tok);
    for (;;) {
        USER_OP_STEP(60, bitand_gap);
        if (!equal(tok, "^"))
            break;
        Token *start = tok;
        node = binary_op(vm, ND_BITXOR, "^", node, bitand_gap(vm, &tok, tok->next),
                         start);
    }
    *rest = tok;
    return node;
}

static Node *equality(VirtualMachine *vm, Token **rest, Token *tok);

// bitand = equality ("&" equality)*
static Node *bitand(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = equality_gap(vm, &tok, tok);
    for (;;) {
        USER_OP_STEP(70, equality_gap);
        if (!equal(tok, "&"))
            break;
        Token *start = tok;
        node         = binary_op(vm, ND_BITAND, "&", node,
                                 equality_gap(vm, &tok, tok->next), start);
    }
    *rest = tok;
    return node;
}

// A constant operand (`sizeof(T) == 8`, `E == E`, `(long)8`) has folded to a
// bare number, so two distinct constants can compare equal without being a
// self-comparison.
static bool is_self_comparison(VirtualMachine *vm, Node *a, Node *b) {
    add_type(vm, a);
    if (is_struct_or_union(a->ty))
        return false;
    Node *operand = a;
    while (operand->kind == ND_CAST)
        operand = operand->lhs;
    return operand->kind != ND_NUM && nodes_structurally_equal(a, b);
}

static Node *relational(VirtualMachine *vm, Token **rest, Token *tok);

static bool is_aggregate(Type *ty);

static void warn_equality(VirtualMachine *vm, const char *sym, Node *lhs,
                          Node *rhs, Token *tok) {
    if (is_flonum(lhs->ty) && is_flonum(rhs->ty))
        warn_tok(vm, tok, CCCC_WARN_FLOAT_EQUAL,
                 "comparing floating-point values with %s is unreliable", sym);
    if (lhs->ty->kind == TY_ENUM && rhs->ty->kind == TY_ENUM &&
        lhs->ty != rhs->ty && type_agg(lhs->ty)->enum_tag &&
        type_agg(rhs->ty)->enum_tag)
        warn_tok(vm, tok, CCCC_WARN_ENUM_COMPARE,
                 "comparison between values of different enum types '%.*s' "
                 "and '%.*s'",
                 type_agg(lhs->ty)->enum_tag->len,
                 type_agg(lhs->ty)->enum_tag->loc,
                 type_agg(rhs->ty)->enum_tag->len,
                 type_agg(rhs->ty)->enum_tag->loc);
}

// A comparison of lhs and rhs. A struct or union operand has no built-in
// comparison. `swap` stores `a > b` as `b < a`.
// A vector never decays to a pointer.
void reject_vector(VirtualMachine *vm, Node *node, Token *tok) {
    add_type(vm, node);
    if (node->ty && node->ty->is_vector && !vm->compiler.in_type_lookahead)
        error_tok(vm, tok, "a vector does not convert to a pointer");
}

Node *new_comparison(VirtualMachine *vm, const char *sym, NodeKind kind,
                            bool swap, Node *lhs, Node *rhs, Token *tok) {
    Node *made = cc_overloaded_binary(vm, sym, lhs, rhs, tok);
    if (made)
        return made;
    Node *lanes = vector_binary(vm, kind, sym, swap ? rhs : lhs,
                                swap ? lhs : rhs, tok);
    if (lanes)
        return lanes;
    if (cc_overload_pending(vm, lhs, rhs)) {
        Node *open = new_binary(vm, kind, swap ? rhs : lhs, swap ? lhs : rhs,
                                tok);
        open->ty   = ty_comptime;
        open->val  = swap ? CC_OPEN_SWAPPED : 0;
        return open;
    }
    if (is_aggregate(lhs->ty) || is_aggregate(rhs->ty))
        error_tok(vm, tok, "invalid operands to %s", sym);
    if (kind == ND_EQ || kind == ND_NE)
        warn_equality(vm, sym, lhs, rhs, tok);
    return swap ? new_binary(vm, kind, rhs, lhs, tok)
                : new_binary(vm, kind, lhs, rhs, tok);
}

// equality = relational ("==" relational | "!=" relational)*
static Node *equality(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = relational_gap(vm, &tok, tok);

    for (;;) {
        USER_OP_STEP(80, relational_gap);
        Token *start = tok;

        if (equal(tok, "==")) {
            Node *rhs = relational_gap(vm, &tok, tok->next);
            if ((vm->compiler.warnings & CCCC_WARN_TAUTOLOGICAL_COMPARE) &&
                is_self_comparison(vm, node, rhs))
                warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                         "self-comparison always evaluates to true");
            node = new_comparison(vm, "==", ND_EQ, false, node, rhs, start);
            continue;
        }

        if (equal(tok, "!=")) {
            Node *rhs = relational_gap(vm, &tok, tok->next);
            if ((vm->compiler.warnings & CCCC_WARN_TAUTOLOGICAL_COMPARE) &&
                is_self_comparison(vm, node, rhs))
                warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                         "self-comparison always evaluates to false");
            node = new_comparison(vm, "!=", ND_NE, false, node, rhs, start);
            continue;
        }

        *rest = tok;
        return node;
    }
}

static Node *shift(VirtualMachine *vm, Token **rest, Token *tok);

// relational = shift ("<" shift | "<=" shift | ">" shift | ">=" shift)*
static Node *relational(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = shift_gap(vm, &tok, tok);

    for (;;) {
        USER_OP_STEP(90, shift_gap);
        Token *start = tok;

        if (equal(tok, "<=") && equal(tok->next, ">") && !tok->next->has_space)
            error_tok(vm, tok,
                      vm->compiler.comptime.in_macro_mode
                          ? "<=> is not available in comptime code; write "
                            "(a > b) - (a < b)"
                          : "<=> needs #include <cccc/operators.h>");

        if (equal(tok, "<")) {
            Node *rhs = shift_gap(vm, &tok, tok->next);
            if (vm->compiler.warnings & CCCC_WARN_TAUTOLOGICAL_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (is_self_comparison(vm, node, rhs))
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "self-comparison always evaluates to false");
                else if (is_integer(node->ty) && node->ty->is_unsigned &&
                         is_const_expr(vm, rhs) && eval(vm, rhs) == 0)
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "comparison of unsigned expression < 0 is always "
                             "false");
            }
            if (vm->compiler.warnings & CCCC_WARN_ENUM_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (node->ty && rhs->ty && node->ty->kind == TY_ENUM &&
                    rhs->ty->kind == TY_ENUM && node->ty != rhs->ty &&
                    type_agg(node->ty)->enum_tag && type_agg(rhs->ty)->enum_tag)
                    warn_tok(vm, start, CCCC_WARN_ENUM_COMPARE,
                             "comparison between values of different enum "
                             "types '%.*s' and '%.*s'",
                             type_agg(node->ty)->enum_tag->len,
                             type_agg(node->ty)->enum_tag->loc,
                             type_agg(rhs->ty)->enum_tag->len,
                             type_agg(rhs->ty)->enum_tag->loc);
            }
            node = new_comparison(vm, "<", ND_LT, false, node, rhs, start);
            continue;
        }

        if (equal(tok, "<=")) {
            Node *rhs = shift_gap(vm, &tok, tok->next);
            if (vm->compiler.warnings & CCCC_WARN_TAUTOLOGICAL_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (is_self_comparison(vm, node, rhs))
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "self-comparison always evaluates to true");
            }
            if (vm->compiler.warnings & CCCC_WARN_ENUM_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (node->ty && rhs->ty && node->ty->kind == TY_ENUM &&
                    rhs->ty->kind == TY_ENUM && node->ty != rhs->ty &&
                    type_agg(node->ty)->enum_tag && type_agg(rhs->ty)->enum_tag)
                    warn_tok(vm, start, CCCC_WARN_ENUM_COMPARE,
                             "comparison between values of different enum "
                             "types '%.*s' and '%.*s'",
                             type_agg(node->ty)->enum_tag->len,
                             type_agg(node->ty)->enum_tag->loc,
                             type_agg(rhs->ty)->enum_tag->len,
                             type_agg(rhs->ty)->enum_tag->loc);
            }
            node = new_comparison(vm, "<=", ND_LE, false, node, rhs, start);
            continue;
        }

        if (equal(tok, ">")) {
            Node *rhs = shift_gap(vm, &tok, tok->next);
            if (vm->compiler.warnings & CCCC_WARN_TAUTOLOGICAL_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (is_self_comparison(vm, node, rhs))
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "self-comparison always evaluates to false");
                else if (is_integer(rhs->ty) && rhs->ty->is_unsigned &&
                         is_const_expr(vm, node) && eval(vm, node) == 0)
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "comparison of 0 > unsigned expression is always "
                             "false");
            }
            if (vm->compiler.warnings & CCCC_WARN_ENUM_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (node->ty && rhs->ty && node->ty->kind == TY_ENUM &&
                    rhs->ty->kind == TY_ENUM && node->ty != rhs->ty &&
                    type_agg(node->ty)->enum_tag && type_agg(rhs->ty)->enum_tag)
                    warn_tok(vm, start, CCCC_WARN_ENUM_COMPARE,
                             "comparison between values of different enum "
                             "types '%.*s' and '%.*s'",
                             type_agg(node->ty)->enum_tag->len,
                             type_agg(node->ty)->enum_tag->loc,
                             type_agg(rhs->ty)->enum_tag->len,
                             type_agg(rhs->ty)->enum_tag->loc);
            }
            // note: a > b is stored as b < a
            node = new_comparison(vm, ">", ND_LT, true, node, rhs, start);
            continue;
        }

        if (equal(tok, ">=")) {
            Node *rhs = shift_gap(vm, &tok, tok->next);
            if (vm->compiler.warnings & CCCC_WARN_TAUTOLOGICAL_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (is_self_comparison(vm, node, rhs))
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "self-comparison always evaluates to true");
                else if (is_integer(node->ty) && node->ty->is_unsigned &&
                         is_const_expr(vm, rhs) && eval(vm, rhs) == 0)
                    warn_tok(vm, start, CCCC_WARN_TAUTOLOGICAL_COMPARE,
                             "comparison of unsigned expression >= 0 is always "
                             "true");
            }
            if (vm->compiler.warnings & CCCC_WARN_ENUM_COMPARE) {
                add_type(vm, node);
                add_type(vm, rhs);
                if (node->ty && rhs->ty && node->ty->kind == TY_ENUM &&
                    rhs->ty->kind == TY_ENUM && node->ty != rhs->ty &&
                    type_agg(node->ty)->enum_tag && type_agg(rhs->ty)->enum_tag)
                    warn_tok(vm, start, CCCC_WARN_ENUM_COMPARE,
                             "comparison between values of different enum "
                             "types '%.*s' and '%.*s'",
                             type_agg(node->ty)->enum_tag->len,
                             type_agg(node->ty)->enum_tag->loc,
                             type_agg(rhs->ty)->enum_tag->len,
                             type_agg(rhs->ty)->enum_tag->loc);
            }
            // note: a >= b is stored as b <= a
            node = new_comparison(vm, ">=", ND_LE, true, node, rhs, start);
            continue;
        }

        *rest = tok;
        return node;
    }
}

static Node *add(VirtualMachine *vm, Token **rest, Token *tok);

// shift = add ("<<" add | ">>" add)*
static Node *shift(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = add_gap(vm, &tok, tok);

    for (;;) {
        USER_OP_STEP(110, add_gap);
        Token *start = tok;

        if (equal(tok, "<<")) {
            Node *rhs = add_gap(vm, &tok, tok->next);
            // Check for error types
            add_type(vm, node);
            add_type(vm, rhs);
            if (is_error_type(node->ty) || is_error_type(rhs->ty)) {
                node     = new_binary(vm, ND_SHL, node, rhs, start);
                node->ty = ty_error;
                continue;
            }
            if (is_aggregate(node->ty) || is_aggregate(rhs->ty) ||
                node->ty->is_vector || rhs->ty->is_vector) {
                node = binary_op(vm, ND_SHL, "<<", node, rhs, start);
                continue;
            }
            if (is_const_expr(vm, rhs)) {
                int64_t rv = eval(vm, rhs);
                if ((vm->compiler.warnings & CCCC_WARN_SHIFT_NEGATIVE_VALUE) &&
                    rv < 0)
                    warn_tok(vm, start, CCCC_WARN_SHIFT_NEGATIVE_VALUE,
                             "left shift by negative amount %lld is undefined "
                             "behaviour",
                             rv);
                if ((vm->compiler.warnings & CCCC_WARN_SHIFT_OVERFLOW) &&
                    rv >= 0) {
                    // integer promotion: types smaller than int promote to int
                    // (4 bytes)
                    int bw = (node->ty->size < 4 ? 4 : node->ty->size) * 8;
                    if (rv >= bw)
                        warn_tok(
                            vm, start, CCCC_WARN_SHIFT_OVERFLOW,
                            "left shift amount %lld >= width of type (%d bits)",
                            rv, bw);
                }
            }
            node = binary_op(vm, ND_SHL, "<<", node, rhs, start);
            continue;
        }

        if (equal(tok, ">>")) {
            Node *rhs = add_gap(vm, &tok, tok->next);
            // Check for error types
            add_type(vm, node);
            add_type(vm, rhs);
            if (is_error_type(node->ty) || is_error_type(rhs->ty)) {
                node     = new_binary(vm, ND_SHR, node, rhs, start);
                node->ty = ty_error;
                continue;
            }
            if (is_aggregate(node->ty) || is_aggregate(rhs->ty) ||
                node->ty->is_vector || rhs->ty->is_vector) {
                node = binary_op(vm, ND_SHR, ">>", node, rhs, start);
                continue;
            }
            if (is_const_expr(vm, rhs)) {
                int64_t rv = eval(vm, rhs);
                if ((vm->compiler.warnings & CCCC_WARN_SHIFT_NEGATIVE_VALUE) &&
                    rv < 0)
                    warn_tok(vm, start, CCCC_WARN_SHIFT_NEGATIVE_VALUE,
                             "right shift by negative amount %lld is undefined "
                             "behaviour",
                             rv);
                if ((vm->compiler.warnings & CCCC_WARN_SHIFT_OVERFLOW) &&
                    rv >= 0) {
                    int bw = (node->ty->size < 4 ? 4 : node->ty->size) * 8;
                    if (rv >= bw)
                        warn_tok(vm, start, CCCC_WARN_SHIFT_OVERFLOW,
                                 "right shift amount %lld >= width of type (%d "
                                 "bits)",
                                 rv, bw);
                }
            }
            node = binary_op(vm, ND_SHR, ">>", node, rhs, start);
            continue;
        }

        *rest = tok;
        return node;
    }
}

// In C, `+` operator is overloaded to perform the pointer arithmetic.
// If p is a pointer, p+n adds not n but sizeof(*p)*n to the value of p,
// so that p+n points to the location n elements (not bytes) ahead of p.
// In other words, we need to scale an integer value before adding to a
// pointer value. This function takes care of the scaling.
// A VLA-row-pointer operand that itself assigns (a cast's size temporaries)
// is spilled to a temporary first: the arithmetic reads those temporaries, and
// C does not sequence the two operands of `+`/`-`/`/`.
bool node_assigns(const Node *n) {
    return n && (n->kind == ND_ASSIGN || node_assigns(n->lhs) ||
                 node_assigns(n->rhs) || node_assigns(node_ctl(n)->cond));
}

static Node *spill_if_assigns(VirtualMachine *vm, Node **operand, Node *prefix,
                              Token *tok) {
    if (!node_assigns(*operand))
        return prefix;
    add_type(vm, *operand);
    Type *ty     = (*operand)->ty;
    Type *char_p = pointer_to(vm, ty_char);
    // An array-typed operand is held by address so it keeps its array type.
    bool  array  = ty->kind == TY_ARRAY || ty->kind == TY_VLA;
    Node *value  = array ? new_unary(vm, ND_ADDR, *operand, tok) : *operand;
    Obj  *tmp    = new_lvar(vm, "", 0, char_p);
    Node *store  = new_binary(vm, ND_ASSIGN, new_var_node(vm, tmp, tok),
                              new_cast(vm, value, char_p), tok);
    Node *back   = new_cast(vm, new_var_node(vm, tmp, tok),
                            array ? pointer_to(vm, ty) : ty);
    *operand     = array ? new_unary(vm, ND_DEREF, back, tok) : back;
    add_type(vm, *operand);
    return prefix ? new_binary(vm, ND_COMMA, prefix, store, tok) : store;
}

static Node *sequence_after(VirtualMachine *vm, Node *prefix, Node *result,
                            Token *tok) {
    return prefix ? new_binary(vm, ND_COMMA, prefix, result, tok) : result;
}

static bool is_aggregate(Type *ty) {
    return ty->kind == TY_STRUCT || ty->kind == TY_UNION;
}

// C requires arithmetic operands to `* /` and unary `+ -`, and integer
// operands to `% & | ^ << >>` and `~`.
bool arith_operand_ok(Type *ty, bool integer_only) {
    if (is_error_type(ty) || is_dependent(ty))
        return true;
    return integer_only ? is_integer(ty) : is_numeric(ty) || is_float16(ty);
}

// The overloaded call for sym, else the built-in node. An operand that is not
// valid for the operator, or a struct or union with no matching function, is
// an error.
static Node *binary_op(VirtualMachine *vm, NodeKind kind, const char *sym,
                       Node *lhs, Node *rhs, Token *tok) {
    Node *made = cc_overloaded_binary(vm, sym, lhs, rhs, tok);
    if (made)
        return made;
    Node *lanes = vector_binary(vm, kind, sym, lhs, rhs, tok);
    if (lanes)
        return lanes;
    if (cc_overload_pending(vm, lhs, rhs)) {
        Node *open = new_binary(vm, kind, lhs, rhs, tok);
        open->ty   = ty_comptime;
        return open;
    }
    if (is_aggregate(lhs->ty) || is_aggregate(rhs->ty) ||
        !arith_operand_ok(lhs->ty, kind != ND_MUL && kind != ND_DIV) ||
        !arith_operand_ok(rhs->ty, kind != ND_MUL && kind != ND_DIV))
        error_tok(vm, tok, "invalid operands to %s", sym);
    return new_binary(vm, kind, lhs, rhs, tok);
}

// A host type's size can differ from cccc's, so native output spells a
// pointer-arithmetic stride over one as `sizeof`.
static Node *stride_node(VirtualMachine *vm, Node *num, Type *base) {
    Type *elem = base;
    while (elem->kind == TY_ARRAY)
        elem = elem->base;
    if (elem->kind == TY_STRUCT || elem->kind == TY_UNION ||
        (elem->origin && elem->size > 1))
        node_misc_mut(vm, num)->layout_ty = base;
    return num;
}

// `void` and function pointers step by 1, as a GNU extension.
static void check_stride(VirtualMachine *vm, Token *tok, Type *base) {
    if (base->kind != TY_VOID && type_is_incomplete(base))
        error_tok(vm, tok, "arithmetic on a pointer to an incomplete type");
}

Node *new_add(VirtualMachine *vm, Node *lhs, Node *rhs, Token *tok) {
    Node *made = cc_overloaded_binary(vm, "+", lhs, rhs, tok);
    if (made)
        return made;
    Node *lanes = vector_binary(vm, ND_ADD, "+", lhs, rhs, tok);
    if (lanes)
        return lanes;
    Node *node = new_element_add(vm, lhs, rhs, tok);
    if (is_dependent(node->ty))
        node->val = 0;
    return node;
}

// The address a subscript reads, where a vector counts as its elements.
Node *new_element_add(VirtualMachine *vm, Node *lhs, Node *rhs, Token *tok) {
    add_type(vm, lhs);
    add_type(vm, rhs);

    // Early exit for error types to prevent cascading errors
    if (is_error_type(lhs->ty) || is_error_type(rhs->ty)) {
        Node *node = new_binary(vm, ND_ADD, lhs, rhs, tok);
        node->ty   = ty_error;
        return node;
    }
    if (is_dependent(lhs->ty) || is_dependent(rhs->ty)) {
        Node *node = new_binary(vm, ND_ADD, lhs, rhs, tok);
        node->ty   = ty_comptime;
        node->val  = CC_OPEN_ELEMENT;
        return node;
    }

    // num + num
    if ((is_numeric(lhs->ty) || is_float16(lhs->ty)) &&
        (is_numeric(rhs->ty) || is_float16(rhs->ty)))
        return new_binary(vm, ND_ADD, lhs, rhs, tok);

    if (lhs->ty->base && rhs->ty->base)
        error_tok(vm, tok, "cannot add two pointers");

    // Canonicalize `num + ptr` to `ptr + num`.
    if (!lhs->ty->base && rhs->ty->base) {
        Node *tmp = lhs;
        lhs       = rhs;
        rhs       = tmp;
    }

    if (!lhs->ty->base)
        error_tok(vm, tok,
                  "invalid operands to + (expected pointer and integer)");

    check_stride(vm, tok, lhs->ty->base);

    // void* arithmetic is a GNU extension; we allow it for compatibility
    if (lhs->ty->base->kind == TY_VOID) {
        warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                 "pointer of type 'void *' used in arithmetic");
        rhs = new_binary(vm, ND_MUL, rhs,
                         new_long(vm, get_vm_size(lhs->ty->base), tok), tok);
        return new_binary(vm, ND_ADD, lhs, rhs, tok);
    }

    // VLA + num
    if (lhs->ty->base->kind == TY_VLA) {
        Node *spill = spill_if_assigns(vm, &lhs, NULL, tok);
        rhs         = new_binary(vm, ND_MUL, rhs,
                                 vla_size_node(vm, lhs->ty->base, tok), tok);
        return sequence_after(vm, spill, new_binary(vm, ND_ADD, lhs, rhs, tok),
                              tok);
    }

    // Function pointer arithmetic is a GNU extension
    if (lhs->ty->base->kind == TY_FUNC)
        warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                 "pointer to a function used in arithmetic");

    // ptr + num
    rhs = new_binary(vm, ND_MUL, rhs,
                     stride_node(vm,
                                 new_long(vm, get_vm_size(lhs->ty->base), tok),
                                 lhs->ty->base),
                     tok);
    return new_binary(vm, ND_ADD, lhs, rhs, tok);
}

// Like `+`, `-` is overloaded for the pointer type.
Node *new_sub(VirtualMachine *vm, Node *lhs, Node *rhs, Token *tok) {
    Node *made = cc_overloaded_binary(vm, "-", lhs, rhs, tok);
    if (made)
        return made;
    Node *lanes = vector_binary(vm, ND_SUB, "-", lhs, rhs, tok);
    if (lanes)
        return lanes;
    add_type(vm, lhs);
    add_type(vm, rhs);

    // Early exit for error types to prevent cascading errors
    if (is_error_type(lhs->ty) || is_error_type(rhs->ty)) {
        Node *node = new_binary(vm, ND_SUB, lhs, rhs, tok);
        node->ty   = ty_error;
        return node;
    }
    if (is_dependent(lhs->ty) || is_dependent(rhs->ty)) {
        Node *node = new_binary(vm, ND_SUB, lhs, rhs, tok);
        node->ty   = ty_comptime;
        return node;
    }

    // num - num
    if ((is_numeric(lhs->ty) || is_float16(lhs->ty)) &&
        (is_numeric(rhs->ty) || is_float16(rhs->ty)))
        return new_binary(vm, ND_SUB, lhs, rhs, tok);

    if (!lhs->ty->base)
        error_tok(vm, tok,
                  "invalid operands to - (left operand is not a pointer)");
    check_stride(vm, tok, lhs->ty->base);

    // VLA - num.: must not fire for VLA - VLA-row-pointer (`&v[1] -
    // &v[0]`) -- rhs->ty->base guards that off, since a plain integer offset
    // has no ->base but a pointer operand does; without the guard this
    // branch ran unconditionally whenever lhs was VLA-row-pointer-typed,
    // treating rhs (itself a pointer) as though it were a raw element count
    // and multiplying two pointer-ish values together, so the genuine ptr-ptr
    // arm below was unreachable for the VLA case.
    if (lhs->ty->base->kind == TY_VLA && !rhs->ty->base) {
        Node *spill = spill_if_assigns(vm, &lhs, NULL, tok);
        rhs         = new_binary(vm, ND_MUL, rhs,
                                 vla_size_node(vm, lhs->ty->base, tok), tok);
        add_type(vm, rhs);
        Node *node = new_binary(vm, ND_SUB, lhs, rhs, tok);
        node->ty   = lhs->ty;
        return sequence_after(vm, spill, node, tok);
    }

    // ptr - num
    if (lhs->ty->base && is_integer(rhs->ty)) {
        if (lhs->ty->base->kind == TY_VOID)
            warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                     "pointer of type 'void *' used in arithmetic");
        else if (lhs->ty->base->kind == TY_FUNC)
            warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                     "pointer to a function used in arithmetic");
        rhs = new_binary(
            vm, ND_MUL, rhs,
            stride_node(vm, new_long(vm, get_vm_size(lhs->ty->base), tok),
                        lhs->ty->base),
            tok);
        add_type(vm, rhs);
        Node *node = new_binary(vm, ND_SUB, lhs, rhs, tok);
        node->ty   = lhs->ty;
        return node;
    }

    // ptr - ptr, which returns how many elements are between the two.
    if (lhs->ty->base && rhs->ty->base) {
        if (lhs->ty->base->kind == TY_VOID || rhs->ty->base->kind == TY_VOID)
            warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                     "pointer of type 'void *' used in arithmetic");
        else if (lhs->ty->base->kind == TY_FUNC ||
                 rhs->ty->base->kind == TY_FUNC)
            warn_tok(vm, tok, CCCC_WARN_POINTER_ARITH,
                     "pointer to a function used in arithmetic");
        Node *spill = NULL;
        if (lhs->ty->base->kind == TY_VLA) {
            spill = spill_if_assigns(vm, &lhs, spill, tok);
            spill = spill_if_assigns(vm, &rhs, spill, tok);
        }
        Node *node = new_binary(vm, ND_SUB, lhs, rhs, tok);
        node->ty   = ty_long;
        // A variably modified row's `size` is a placeholder: divide by what
        // the row measures as the program runs. The cast keeps the division
        // signed, so `&v[0] - &v[1]` is -1.
        if (lhs->ty->base->kind == TY_VLA) {
            Node *divisor = new_cast(
                vm, vla_size_node(vm, lhs->ty->base, tok), ty_long);
            add_type(vm, divisor);
            return sequence_after(
                vm, spill, new_binary(vm, ND_DIV, node, divisor, tok), tok);
        }
        return new_binary(
            vm, ND_DIV, node,
            stride_node(vm, new_num(vm, lhs->ty->base->size, tok),
                        lhs->ty->base),
            tok);
    }

    error_tok(vm, tok, "invalid operands to -");
    return NULL;
}

static Node *mul(VirtualMachine *vm, Token **rest, Token *tok);

// add = mul ("+" mul | "-" mul)*
static Node *add(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = mul_gap(vm, &tok, tok);

    for (;;) {
        USER_OP_STEP(120, mul_gap);
        Token *start = tok;

        if (equal(tok, "+") || equal(tok, "-")) {
            bool  plus = equal(tok, "+");
            Node *rhs  = mul_gap(vm, &tok, tok->next);
            node = plus ? new_add(vm, node, rhs, start)
                        : new_sub(vm, node, rhs, start);
            continue;
        }

        *rest = tok;
        return node;
    }
}

// mul = cast ("*" cast | "/" cast | "%" cast)*
static Node *mul(VirtualMachine *vm, Token **rest, Token *tok) {
    Node *node = cast_gap(vm, &tok, tok);

    for (;;) {
        USER_OP_STEP(130, cast_gap);
        Token *start = tok;

        if (equal(tok, "*")) {
            Node *rhs = cast_gap(vm, &tok, tok->next);
            // Check for error types
            add_type(vm, node);
            add_type(vm, rhs);
            if (is_error_type(node->ty) || is_error_type(rhs->ty)) {
                node     = new_binary(vm, ND_MUL, node, rhs, start);
                node->ty = ty_error;
                continue;
            }
            node = binary_op(vm, ND_MUL, "*", node, rhs, start);
            continue;
        }

        if (equal(tok, "/")) {
            Node *rhs = cast_gap(vm, &tok, tok->next);
            // Check for error types
            add_type(vm, node);
            add_type(vm, rhs);
            if (is_error_type(node->ty) || is_error_type(rhs->ty)) {
                node     = new_binary(vm, ND_DIV, node, rhs, start);
                node->ty = ty_error;
                continue;
            }
            node = binary_op(vm, ND_DIV, "/", node, rhs, start);
            continue;
        }

        if (equal(tok, "%")) {
            Node *rhs = cast_gap(vm, &tok, tok->next);
            // Check for error types
            add_type(vm, node);
            add_type(vm, rhs);
            if (is_error_type(node->ty) || is_error_type(rhs->ty)) {
                node     = new_binary(vm, ND_MOD, node, rhs, start);
                node->ty = ty_error;
                continue;
            }
            node = binary_op(vm, ND_MOD, "%", node, rhs, start);
            continue;
        }

        *rest = tok;
        return node;
    }
}

// cast = "(" type-name ")" cast | unary
// True for a token that can start an operand but not continue an expression
// after `)`: unlike `-`, `*`, `&` or `(`, it has no binary reading.
static bool cast_operand_only(Token *tok) {
    return tok->kind == TK_IDENT || tok->kind == TK_NUM ||
           tok->kind == TK_STR || equal(tok, "sizeof") ||
           equal(tok, "_Alignof") || equal(tok, "alignof") ||
           equal(tok, "_Generic");
}

Node *cast(VirtualMachine *vm, Token **rest, Token *tok) {
    cc_stack_check(vm, tok);
    if (is_compound_literal_head(vm, tok))
        return unary(vm, rest, tok);

    if (equal(tok, "(") && is_type_name_start(vm, tok->next)) {
        Token *start = tok;
        Type  *ty    = typename(vm, &tok, tok->next);
        tok          = skip(vm, tok, ")");

        Node *expr   = cast(vm, &tok, tok);
        Node *kept = vm->compiler.in_type_lookahead
                         ? NULL
                         : vector_cast(vm, expr, ty, start);
        if (kept) {
            *rest = tok;
            return kept;
        }

        // Warn when a cast discards the _Atomic qualifier from a pointer type.
        // <stdatomic.h>'s macros cast for the host compiler's sake.
        if ((vm->flags & CCCC_THREAD_SAFETY) &&
            !(start->file && start->file->is_system_header) &&
            !vm->compiler.in_type_lookahead) {
            add_type(vm, expr);
            if (expr->ty && ty && expr->ty->kind == TY_PTR &&
                ty->kind == TY_PTR && expr->ty->base && ty->base &&
                expr->ty->base->is_atomic && !ty->base->is_atomic) {
                warn_tok(
                    vm, start, CCCC_WARN_DISCARDED_QUALIFIERS,
                    "cast discards '_Atomic' qualifier from pointer type; "
                    "non-atomic access to atomic object may cause data races");
            }
        }

        // -Wcast-qual and -Wcast-align: need expr->ty populated.
        if (!vm->compiler.in_type_lookahead &&
            (vm->compiler.warnings &
             (CCCC_WARN_CAST_QUAL | CCCC_WARN_CAST_ALIGN))) {
            add_type(vm, expr);
        }

        // -Wcast-qual: explicit cast drops const/volatile/restrict from
        // pointee.
        if (!vm->compiler.in_type_lookahead &&
            (vm->compiler.warnings & CCCC_WARN_CAST_QUAL) && expr->ty && ty &&
            expr->ty->kind == TY_PTR && ty->kind == TY_PTR && expr->ty->base &&
            ty->base) {
            Type *fb = expr->ty->base, *tb = ty->base;
            char  qbuf[128];
            qbuf[0] = '\0';
            if (fb->is_const && !tb->is_const)
                strcat(qbuf, "'const'");
            if (fb->is_volatile && !tb->is_volatile) {
                if (qbuf[0])
                    strcat(qbuf, ", ");
                strcat(qbuf, "'volatile'");
            }
            if (fb->is_restrict && !tb->is_restrict) {
                if (qbuf[0])
                    strcat(qbuf, ", ");
                strcat(qbuf, "'restrict'");
            }
            if (qbuf[0]) {
                int qcount = (fb->is_const && !tb->is_const) +
                             (fb->is_volatile && !tb->is_volatile) +
                             (fb->is_restrict && !tb->is_restrict);
                warn_tok(
                    vm, start, CCCC_WARN_CAST_QUAL,
                    "cast discards %s qualifier%s from pointer target type",
                    qbuf, qcount > 1 ? "s" : "");
            }
        }

        // -Wcast-align: explicit cast raises pointer alignment requirement.
        if (!vm->compiler.in_type_lookahead &&
            (vm->compiler.warnings & CCCC_WARN_CAST_ALIGN) && expr->ty && ty &&
            expr->ty->kind == TY_PTR && ty->kind == TY_PTR && expr->ty->base &&
            ty->base && ty->base->align > expr->ty->base->align)
            warn_tok(vm, start, CCCC_WARN_CAST_ALIGN,
                     "cast increases required alignment of target type");

        // Casting a struct to its own type is a GNU extension; any other
        // cast to or from an aggregate is a constraint violation.
        if (!vm->compiler.in_type_lookahead && ty && ty->kind != TY_VOID) {
            add_type(vm, expr);
            check_aggregate_conversion(vm, expr, ty, start, AGGR_CAST);
        }

        // type cast
        add_type(vm, expr);
        bool  pending = is_dependent(expr->ty) && ty->kind != TY_VOID;
        Node *node =
            pending ? cc_defer_conversion(vm, expr, unqualified(vm, ty),
                                          AGGR_CAST, 0)
                    : new_cast(vm, expr, unqualified(vm, ty));
        if (!pending)
            node->tok = start;
        node->is_explicit_cast = true;

        // A cast to a variably modified type evaluates its lengths when
        // reached, before the operand.
        if (!vm->compiler.in_type_lookahead && ty && type_contains_vla(ty))
            node = new_binary(vm, ND_COMMA, compute_vla_size(vm, ty, start),
                              node, start);

        *rest = tok;
        return node;
    }

    // `(Foo)` followed by a token that cannot continue a parenthesised
    // expression is a cast to an unknown type.
    Token *saved = vm->compiler.type_name_candidate;
    if (equal(tok, "(") && tok->next->kind == TK_IDENT &&
        equal(tok->next->next, ")") && cast_operand_only(tok->next->next->next))
        vm->compiler.type_name_candidate = tok->next;
    Node *node                       = unary(vm, rest, tok);
    vm->compiler.type_name_candidate = saved;
    return node;
}

// __builtin_classify_type's result: gcc's typeclass.h codes, reused where a
// CCCC type maps directly onto one. Only the exact numeric value of
// CCCC_COMPLEX_TYPE_CLASS is load-bearing (the discriminant <stdarg.h>'s
// va_arg uses to detect a by-pointer variadic complex argument); the rest
// exist for __has_builtin/gcc-compatibility and are not otherwise consumed by
// CCCC itself.
enum {
    CCCC_VOID_TYPE_CLASS     = 0,
    CCCC_INTEGER_TYPE_CLASS  = 1,
    CCCC_CHAR_TYPE_CLASS     = 2,
    CCCC_ENUMERAL_TYPE_CLASS = 3,
    CCCC_BOOLEAN_TYPE_CLASS  = 4,
    CCCC_POINTER_TYPE_CLASS  = 5,
    CCCC_REAL_TYPE_CLASS     = 8,
    CCCC_COMPLEX_TYPE_CLASS  = 9,
    CCCC_FUNCTION_TYPE_CLASS = 10,
    CCCC_RECORD_TYPE_CLASS   = 12,
    CCCC_UNION_TYPE_CLASS    = 13,
    CCCC_ARRAY_TYPE_CLASS    = 14,
};

int64_t classify_type_code(Type *ty) {
    if (!ty)
        return -1; // no_type_class
    switch (ty->kind) {
        case TY_VOID:
            return CCCC_VOID_TYPE_CLASS;
        case TY_BOOL:
            return CCCC_BOOLEAN_TYPE_CLASS;
        case TY_CHAR:
            return CCCC_CHAR_TYPE_CLASS;
        case TY_ENUM:
            return CCCC_ENUMERAL_TYPE_CLASS;
        case TY_PTR:
            return CCCC_POINTER_TYPE_CLASS;
        case TY_FLOAT:
        case TY_DOUBLE:
        case TY_LDOUBLE:
        case TY_DECIMAL32:
        case TY_DECIMAL64:
        case TY_DECIMAL128:
            return CCCC_REAL_TYPE_CLASS;
        case TY_COMPLEX:
            return CCCC_COMPLEX_TYPE_CLASS;
        case TY_FUNC:
            return CCCC_FUNCTION_TYPE_CLASS;
        case TY_STRUCT:
            return CCCC_RECORD_TYPE_CLASS;
        case TY_UNION:
            return CCCC_UNION_TYPE_CLASS;
        case TY_ARRAY:
        case TY_VLA:
            return CCCC_ARRAY_TYPE_CLASS;
        default:
            // SHORT, INT, LONG, BITINT, NULLPTR_T, etc.
            return CCCC_INTEGER_TYPE_CLASS;
    }
}

// Rebuilds a node typed before the comptime calls below it expanded. The
// operands must be expanded and typed; the result takes node's place.
Node *cc_retype(VirtualMachine *vm, Node *node) {
    if (node->kind == ND_CAST && node_misc(node)->pending_conv)
        return cc_settle_conversion(vm, node);
    if (node->kind == ND_FUNCALL && node_misc(node)->pending_fpclass)
        return cc_retype_fpclass(vm, node);
    if (node->kind == ND_FUNCALL && node_misc(node)->tgmath_fns)
        return cc_retype_tgmath(vm, node);
    if (node->validate_after_expansion) {
        node->validate_after_expansion = false;
        call_validate(vm, node->lhs, node->func_ty, node->args, node->tok);
    }
    if (node->kind != ND_NOT || !is_dependent(node->ty))
        check_condition_operands(vm, node);
    if (!is_dependent(node->ty))
        return node;
    Node  *l = node->lhs, *r = node->rhs, *out;
    Token *tok = node->tok;
    switch (node->kind) {
        case ND_ADD:
            if (node->val == CC_OPEN_ELEMENT) {
                out = cc_overloaded_subscript(vm, l, r, tok);
                if (out) { // node is what the subscript's ND_DEREF reads
                    out = out->lhs;
                    break;
                }
                bool rvalue;
                l   = vector_subscript(vm, l, &rvalue, tok);
                out = new_element_add(vm, l, r, tok);
            } else {
                out = new_add(vm, l, r, tok);
            }
            break;
        case ND_VECTOR_OP:
            out = vector_operation(vm, (int)node->val, l, r, tok);
            break;
        case ND_SUB:
            out = new_sub(vm, l, r, tok);
            break;
        case ND_MUL:
            out = binary_op(vm, ND_MUL, "*", l, r, tok);
            break;
        case ND_DIV:
            out = binary_op(vm, ND_DIV, "/", l, r, tok);
            break;
        case ND_MOD:
            out = binary_op(vm, ND_MOD, "%", l, r, tok);
            break;
        case ND_BITAND:
            out = binary_op(vm, ND_BITAND, "&", l, r, tok);
            break;
        case ND_BITOR:
            out = binary_op(vm, ND_BITOR, "|", l, r, tok);
            break;
        case ND_BITXOR:
            out = binary_op(vm, ND_BITXOR, "^", l, r, tok);
            break;
        case ND_SHL:
            out = binary_op(vm, ND_SHL, "<<", l, r, tok);
            break;
        case ND_SHR:
            out = binary_op(vm, ND_SHR, ">>", l, r, tok);
            break;
        case ND_EQ:
            out = new_comparison(vm, "==", ND_EQ, false, l, r, tok);
            break;
        case ND_NE:
            out = new_comparison(vm, "!=", ND_NE, false, l, r, tok);
            break;
        case ND_LT:
            out = node->val == CC_OPEN_SWAPPED
                      ? new_comparison(vm, ">", ND_LT, true, r, l, tok)
                      : new_comparison(vm, "<", ND_LT, false, l, r, tok);
            break;
        case ND_LE:
            out = node->val == CC_OPEN_SWAPPED
                      ? new_comparison(vm, ">=", ND_LE, true, r, l, tok)
                      : new_comparison(vm, "<=", ND_LE, false, l, r, tok);
            break;
        case ND_NEG:
            out = cc_unary_negate(vm, l, tok);
            break;
        case ND_NOT:
            out = cc_unary_not(vm, l, tok);
            check_condition_operands(vm, out);
            break;
        case ND_BITNOT:
            out = cc_unary_bitnot(vm, l, tok);
            break;
        case ND_DEREF:
            out = cc_unary_deref(vm, l, tok);
            break;
        case ND_MEMBER:
            out = cc_member_ref(vm, l, tok);
            break;
        // A conversion left open, which one being in `val`.
        case ND_CAST:
            if (node->val == CC_OPEN_FLOATING)
                out = is_integer(l->ty) ? new_cast(vm, l, ty_double) : l;
            else if (node->val == CC_OPEN_PROMOTE)
                out = l->ty->kind == TY_FLOAT ? new_cast(vm, l, ty_double)
                                              : promote_operand(vm, l);
            else
                out = cc_unary_plus(vm, l, tok);
            break;
        case ND_STMT_EXPR:
            if (node->body->kind == ND_BLOCK && !node->body->next)
                node->body = cc_stmt_expr_body(vm, node->body);
            node->ty = NULL;
            add_type(vm, node);
            return node;
        default:
            node->ty = NULL;
            add_type(vm, node);
            return node;
    }
    add_type(vm, out);
    out->next = node->next;
    return out;
}
