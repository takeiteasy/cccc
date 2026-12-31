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

// Declarations and initializers: declaration(), the array/struct/union
// initializer grammar, VLA-init lowering, and local/global initializer
// codegen-facing helpers (lvar_initializer/gvar_initializer).

#include "./parse_internal.h"
#include <float.h>
#include "host.h"

static void validate_constexpr_initializer(VirtualMachine *vm, Obj *var,
                                           Initializer *init, Token *tok);

// Generate code for computing a VLA size. The length expression runs here,
// once, into a temporary that replaces vla_len: later spellings of the type
// (declarator, cast, typedef use) read the temporary instead of re-running it.
Node *compute_vla_size(VirtualMachine *vm, Type *ty, Token *tok) {
    Node *node = new_node(vm, ND_NULL_EXPR, tok);
    if (ty->base)
        node = new_binary(vm, ND_COMMA, node,
                          compute_vla_size(vm, ty->base, tok), tok);

    // Already evaluated: a typedef'd or typeof'd VLA keeps the size from the
    // point it was declared. A prototype only names another parameter's type,
    // which the body sizes.
    if (ty->kind != TY_VLA || type_arr(ty)->vla_size || vm->compiler.proto_params)
        return node;

    Node *base_sz;
    if (ty->base->kind == TY_VLA)
        base_sz = new_var_node(vm, type_arr(ty->base)->vla_size, tok);
    else
        base_sz =
            new_num(vm, get_vm_size(ty->base), tok); // Use VM-adjusted size

    if (type_arr(ty)->vla_len) {
        Obj *len = new_lvar(vm, "", 0, ty_long);
        node = new_binary(vm, ND_COMMA, node,
                          new_binary(vm, ND_ASSIGN, new_var_node(vm, len, tok),
                                     type_arr(ty)->vla_len, tok),
                          tok);
        type_arr_mut(vm, ty)->vla_len = new_var_node(vm, len, tok);
    }

    type_arr_mut(vm, ty)->vla_size = new_lvar(vm, "", 0, ty_ulong);
    Node *expr                     = new_binary(
        vm, ND_ASSIGN, new_var_node(vm, type_arr(ty)->vla_size, tok),
        new_binary(vm, ND_MUL, type_arr(ty)->vla_len, base_sz, tok), tok);
    return new_binary(vm, ND_COMMA, node, expr, tok);
}

// The size in bytes of a variably modified type. A prototype's types have no
// size variable, so theirs is worked out from the lengths; `[*]` has none, and
// that code never runs.
Node *vla_size_node(VirtualMachine *vm, Type *ty, Token *tok) {
    if (ty->kind != TY_VLA)
        return new_num(vm, get_vm_size(ty), tok);
    if (type_arr(ty)->vla_size)
        return new_var_node(vm, type_arr(ty)->vla_size, tok);
    Node *len = type_arr(ty)->vla_len;
    if (!len)
        len = new_num(vm, 1, tok);
    return new_binary(vm, ND_MUL, new_cast(vm, len, ty_ulong),
                      vla_size_node(vm, ty->base, tok), tok);
}

static Node *new_alloca(VirtualMachine *vm, Node *sz) {
    Node *node = new_unary(
        vm, ND_FUNCALL, new_var_node(vm, vm->compiler.builtin_alloca, sz->tok),
        sz->tok);
    node->func_ty = vm->compiler.builtin_alloca->ty;
    node->ty      = vm->compiler.builtin_alloca->ty->return_ty;
    node->args    = sz;
    // this helper is only ever called to back a VLA declaration's
    // lowering (see its one call site below), never for an explicit
    // `__builtin_alloca`/`__builtin_alloca_with_align` call -- those build
    // their own ND_FUNCALL directly in primary()/unary() and never go
    // through here. Tags the node so codegen.c's ND_FUNCALL case can emit
    // ALCV (ALLOC_KIND_FRAME, block-scoped) instead of ALCA (ALLOC_KIND_
    // ALLOCA, frame-scoped) for it.
    node->is_vla_alloca_call = true;
    add_type(vm, sz);
    return node;
}

static Node *create_vla_init(VirtualMachine *vm, Initializer *init, Type *ty,
                             Obj *var, Token *tok);
static Initializer *initializer(VirtualMachine *vm, Token **rest, Token *tok,
                                Type *ty, Type **new_ty, bool construct);

// declaration = declspec (declarator ("=" expr)? ("," declarator ("="
// expr)?)*)? ";"
typedef struct {
    Obj **vars;
    int   count, cap;
} DeclVars;

static void decl_vars_add(VirtualMachine *vm, DeclVars *dv, Obj *var) {
    if (dv->count == dv->cap) {
        int   cap  = dv->cap ? dv->cap * 2 : 4;
        Obj **vars = arena_alloc(&vm->compiler.parser_arena,
                                 (size_t)cap * sizeof(Obj *));
        if (dv->count)
            memcpy(vars, dv->vars, (size_t)dv->count * sizeof(Obj *));
        dv->vars = vars;
        dv->cap  = cap;
    }
    dv->vars[dv->count++] = var;
}

Node *declaration(VirtualMachine *vm, Token **rest, Token *tok, Type *basety,
                  VarAttr *attr) {
    Type *auto_first = NULL;
    Node  head = {};
    Node *cur  = &head;
    int   i    = 0;
    DeclVars dv   = {};

    while (!equal(tok, ";")) {
        if (i++ > 0)
            tok = skip(vm, tok, ",");

        DeclName dn;
        Type    *ty = object_declarator(vm, &tok, tok, basety, &dn, attr);

        warn_unused_packed(vm, dn.own_packed);
        reject_fn_initializer(vm, ty, dn, tok);
        if (ty->kind == TY_FUNC && dn.tok && !attr->is_auto) {
            declare_function_prototype(vm, ty, dn, attr, tok);
            continue;
        }

        // A tag body's own attributes run at file scope only.
        if (basety && basety->kind != TY_PTR &&
            has_unhandled_attrs(type_attrs(basety)->custom_attrs))
            error_tok(vm, dn.tok ? dn.tok : tok,
                      "custom attributes on a type are only supported on "
                      "file-scope declarations");
        CustomAttrUse *local_uses =
            clone_custom_attr_list(vm, attr ? attr->custom_attrs : NULL);
        append_custom_attr_list(
            &local_uses,
            clone_custom_attr_list(vm, type_attrs(ty)->custom_attrs));
        if (type_takes_object_attrs(ty) && attr)
            ty = with_custom_attrs(vm, ty, attr->custom_attrs);

        if (ty->kind == TY_VOID) {
            if (vm->collect_errors &&
                error_tok_recover(vm, tok, "variable declared void")) {
                // Skip to next declarator or end of declaration
                tok = skip_to_decl_boundary(vm, tok);
                if (equal(tok, ";"))
                    break;
                if (equal(tok, ","))
                    continue;
                break;
            }
            error_tok(vm, tok, "variable declared void");
        }

        if (!dn.tok) {
            if (vm->collect_errors &&
                error_tok_recover(vm, dn.pos, "variable name omitted")) {
                // Skip to next declarator or end of declaration
                tok = skip_to_decl_boundary(vm, tok);
                if (equal(tok, ";"))
                    break;
                if (equal(tok, ","))
                    continue;
                break;
            }
            error_tok(vm, dn.pos, "variable name omitted");
        }

        check_redeclaration(vm, dn.tok, DECL_OBJECT);

        if (attr && attr->is_tls && !attr->is_static)
            error_tok(vm, dn.tok,
                      "function-scope '%.*s' implicitly auto and declared "
                      "'_Thread_local'",
                      (int)dn.tok->len, dn.tok->loc);

        if (attr && attr->is_constexpr && ty->kind == TY_VLA)
            error_tok(
                vm, dn.tok,
                "constexpr object may not have variable length array type");

        // C23 auto / GNU __auto_type inference
        if (attr && attr->is_auto) {
            Token *name_tok = dn.tok;
            int    decl_depth =
                check_auto_declarator(vm, attr, ty, dn.tok,
                                      /*is_extra_declarator=*/i > 1);
            if (!equal(tok, "="))
                error_tok(vm, name_tok,
                          attr->is_gnu_auto_type
                              ? "'__auto_type' requires an initialized data "
                                "declaration"
                              : "declaration of variable '%.*s' with deduced "
                                "type 'auto' requires an initializer",
                          (int)name_tok->len, name_tok->loc);
            if (equal(tok->next, "{"))
                error_tok(vm, tok->next, "cannot use 'auto' with array in C");

            // Parse initializer expression to infer type
            Token *eq_tok    = tok;
            Node  *init_expr = assign(vm, &tok, tok->next);
            add_type(vm, init_expr);
            cc_reject_bitfield_operand(
                vm, eq_tok->next, init_expr,
                attr->is_gnu_auto_type ? "__auto_type" : "auto");
            cc_reject_dependent(vm, init_expr);
            Type *deduced =
                auto_declared_type(vm, ty, auto_deduced_type(vm, init_expr->ty));
            if (deduced->kind == TY_PTR && attr->custom_attrs)
                deduced = with_custom_attrs(vm, deduced, attr->custom_attrs);

            // Validate pointer depth: declarator stars must not exceed inferred
            // type depth
            if (count_ptr_depth(deduced) < decl_depth) {
                char stars[16] = "";
                for (int i = 0; i < decl_depth && i < 15; i++)
                    stars[i] = '*';
                error_tok(vm, name_tok,
                          "variable '%.*s' with type 'auto%s%s' has "
                          "incompatible initializer",
                          (int)name_tok->len, name_tok->loc,
                          decl_depth > 0 ? " " : "", stars);
            }

            check_auto_same_type(vm, attr, &auto_first, deduced, decl_depth,
                                 name_tok);

            if (attr->is_static) {
                warn_if_shadowing(vm, name_tok);
                drop_cleanup_attr(vm, deduced, attr, name_tok);
                Obj *var             = new_anon_gvar(vm, deduced);
                obj_add_linkage(vm, var, attr->opaque, false, NULL);
                decl_vars_add(vm, &dv, var);
                var->tok             = name_tok;
                set_var_align(vm, var, name_tok, deduced, attr, dn.align);
                var->display_name    = get_ident(vm, name_tok);
                var->is_local_symbol = true;
                var->is_tls          = attr->is_tls;
                obj_fn_mut(vm, var)->static_owner    = vm->compiler.current_fn;
                var->is_constexpr    = attr->is_constexpr;
                var->is_maybe_unused = ty->is_maybe_unused;
                var->is_deprecated   = ty->is_deprecated;
                obj_set_deprecated_msg(vm, var, type_attrs(ty)->deprecated_msg);
                push_scope(vm, get_ident(vm, name_tok), name_tok->len)->var =
                    var;
                queue_local_attrs(vm, var, local_uses);
                Token *tmp = eq_tok;
                gvar_initializer(vm, &tmp, eq_tok->next, var);
                continue;
            }

            Obj *var = new_lvar_at(vm, name_tok, deduced);
            decl_vars_add(vm, &dv, var);
            queue_local_attrs(vm, var, local_uses);
            set_var_align(vm, var, name_tok, deduced, attr, dn.align);
            if (attr->is_block_var)
                var->is_block_var = true;
            if (attr->is_constexpr) {
                var->is_constexpr = true;
                Initializer *cinit = new_initializer(vm, deduced, false);
                cinit->expr        = init_expr;
                validate_constexpr_initializer(vm, var, cinit, eq_tok->next);
            }
            claim_cleanup(vm, var, attr);
            Node *marker = NULL;
            if (obj_attr(var)->cleanup_fn)
                marker = cur = cur->next = new_cleanup_decl(vm, var, name_tok);

            vm->compiler.initializing_var = var;
            Node *lhs                     = new_var_node(vm, var, name_tok);
            add_type(vm, lhs);
            Node *asgn = new_binary(vm, ND_ASSIGN, lhs, init_expr, name_tok);
            add_type(vm, asgn);
            cur = cur->next = new_unary(vm, ND_EXPR_STMT, asgn, name_tok);
            if (obj_attr(var)->cleanup_fn)
                cleanup_open_after(vm, var, marker, cur);
            continue;
        }

        if (attr && attr->is_static) {
            if (ty->kind == TY_VLA)
                error_tok(vm, dn.tok,
                          "a static array must have a constant length");
            // static local variable
            warn_if_shadowing(vm, dn.tok);
            drop_cleanup_attr(vm, ty, attr, dn.tok);
            Obj *var             = new_anon_gvar(vm, ty);
            obj_add_linkage(vm, var, attr->opaque, false, NULL);
            decl_vars_add(vm, &dv, var);
            var->tok                             = dn.tok;
            set_var_align(vm, var, dn.tok, ty, attr, dn.align);
            var->display_name                    = get_ident(vm, dn.tok);
            var->is_local_symbol = true;
            var->is_tls          = attr->is_tls;
            obj_fn_mut(vm, var)->static_owner    = vm->compiler.current_fn;
            var->is_constexpr    = attr->is_constexpr;
            var->is_maybe_unused = ty->is_maybe_unused;
            var->is_deprecated   = ty->is_deprecated;
            obj_set_deprecated_msg(vm, var, type_attrs(ty)->deprecated_msg);
            push_scope(vm, get_ident(vm, dn.tok), dn.tok->len)->var = var;
            queue_local_attrs(vm, var, local_uses);
            if (equal(tok, "="))
                gvar_initializer(vm, &tok, tok->next, var);
            else if (attr->is_constexpr)
                error_tok(vm, dn.tok,
                          "constexpr object requires an initializer");
            continue;
        }

        // Generate code for computing a VLA size. We need to do this
        // even if ty is not VLA because ty may be a pointer to VLA
        // (e.g. int (*foo)[n][m] where n and m are variables.)
        cur = cur->next =
            new_unary(vm, ND_EXPR_STMT, compute_vla_size(vm, ty, tok), tok);

        if (ty->kind == TY_VLA) {
            // Variable length arrays (VLAs) are translated to alloca() calls.
            // For example, `int x[n+2]` is translated to `tmp = n + 2,
            // x = alloca(tmp)`.
            Obj *var = new_lvar_at(vm, dn.tok, ty);
            decl_vars_add(vm, &dv, var);
            queue_local_attrs(vm, var, local_uses);
            claim_cleanup(vm, var, attr);
            Token *tok_local = dn.tok;
            Node  *expr      = new_binary(
                vm, ND_ASSIGN, new_vla_ptr(vm, var, tok_local),
                new_alloca(vm,
                           new_var_node(vm, type_arr(ty)->vla_size, tok_local)),
                tok_local);

            cur = cur->next = new_unary(vm, ND_EXPR_STMT, expr, tok_local);
            Node *alloca_stmt = cur;
            if (obj_attr(var)->cleanup_fn)
                cleanup_open_after(vm, var, NULL, cur);

            // Handle VLA initialization if present
            if (equal(tok, "=")) {
                tok = tok->next;
                Type        *new_ty;
                Initializer *init =
                    initializer(vm, &tok, tok, ty, &new_ty, false);
                Node *init_node = create_vla_init(vm, init, ty, var, tok_local);
                // Elements without an initializer are zero. ->rhs holds the
                // byte count, which ty->size does not know.
                Node *zero = new_node(vm, ND_MEMZERO, tok_local);
                zero->var  = var;
                zero->rhs =
                    new_var_node(vm, type_arr(ty)->vla_size, tok_local);
                Node *store = init_node ? new_binary(vm, ND_COMMA, zero,
                                                     init_node, tok_local)
                                        : zero;
                cur = cur->next =
                    new_unary(vm, ND_EXPR_STMT, store, tok_local);
                if (obj_attr(var)->cleanup_fn)
                    cleanup_open_after(vm, var, alloca_stmt, cur);
            }

            continue;
        }

        Obj *var = new_lvar_at(vm, dn.tok, ty);
        decl_vars_add(vm, &dv, var);
        queue_local_attrs(vm, var, local_uses);
        if (attr && attr->is_constexpr) {
            var->is_constexpr = true;
        }
        set_var_align(vm, var, dn.tok, ty, attr, dn.align);
        if (attr && attr->is_block_var)
            var->is_block_var = true;
        claim_cleanup(vm, var, attr);
        Node *marker = NULL;
        if (obj_attr(var)->cleanup_fn)
            marker = cur = cur->next = new_cleanup_decl(vm, var, dn.tok);
        if (equal(tok, "=")) {
            // Mark this variable as being initialized (allows const
            // initialization) NOTE: Don't clear this until after add_type is
            // called on the function body For now, just set it and it will be
            // cleared when next variable is initialized This works because
            // initializations happen sequentially
            vm->compiler.initializing_var = var;
            Node *expr = lvar_initializer(vm, &tok, tok->next, var);
            // Typed here: initializing_var names only the declarator being
            // parsed, so a later one would make this a const assignment.
            add_type(vm, expr);
            // a pointer-to-VLA local's declarator reads a
            // runtime variable (`int (*p)[n]`), so it can't be hoisted to
            // the top of the function -- record this initializer as the
            // in-place declaration site (serialize_decl.c looks for it by
            // pointer identity). `expr` is exactly the scalar
            // ND_ASSIGN(ND_VAR(var), ...) create_lvar_init/lvar_initializer
            // build for a non-aggregate initializer; var->ty is never itself
            // TY_VLA here (that's a separate declaration() branch above,
            // using ND_VLA_PTR + alloca()), so type_contains_vla only
            // matches a pointer/array chain whose base is a VLA. A __block
            // one lives in a heap box, whose pointer is hoisted.
            if (type_contains_vla(var->ty) && !var->is_block_var)
                obj_size_mut(vm, var)->deferred_vla_ptr_init = expr;
            cur = cur->next = new_unary(vm, ND_EXPR_STMT, expr, tok);
            if (obj_size(var)->deferred_vla_ptr_init == expr)
                cur->var = var;
            if (obj_attr(var)->cleanup_fn)
                cleanup_open_after(vm, var, marker, cur);
            // Don't clear here - will be cleared by next init or at end of
            // parsing

            // track `ptr = malloc-family(const size)` initializers so
            // __builtin_object_size can resolve the allocation size, provided
            // the pointer is never reassigned or address-taken (checked by
            // resolve_objsize_queries once the whole function is parsed).
            // Only the plain scalar-assignment shape qualifies — is_aggregate
            // in lvar_initializer wraps aggregates in an ND_COMMA, which we
            // don't try to unwrap.
            if (var->ty->kind == TY_PTR && expr->kind == ND_ASSIGN &&
                expr->lhs->kind == ND_VAR && expr->lhs->var == var) {
                int  alloc_size;
                Obj *base;
                int  base_offset;
                if (objsize_alloc_from_call(vm, expr->rhs, &alloc_size)) {
                    var->objsize_has_alloc   = true;
                    obj_size_mut(vm, var)->objsize_alloc       = alloc_size;
                    obj_size_mut(vm, var)->objsize_init_assign = expr;
                    obj_size_mut(vm, var)->objsize_decl_fn     = vm->compiler.current_fn;
                } else if (objsize_peel_offset_chain(vm, expr->rhs, &base,
                                                     &base_offset, -1) &&
                           ((base->objsize_has_alloc &&
                             obj_size(base)->objsize_decl_fn ==
                                 vm->compiler.current_fn) ||
                            (base->ty && base->ty->kind == TY_ARRAY &&
                             base->ty->size > 0))) {
                    // `q = p + const`, where p is itself alloc-tracked
                    // (directly or transitively) and declared in the same
                    // function. q's effective size is resolved at query time
                    // by following objsize_derived_from -- see
                    // objsize_effective_remaining -- so this only records the
                    // link, not a concrete size. Restricting to p being
                    // declared in the *same* function sidesteps the same
                    // nested-fn/block timing hazard documented on
                    // objsize_decl_fn: a cross-function derivation could
                    // resolve (and freeze) before a later reassignment in the
                    // enclosing scope is even parsed.
                    //
                    // a base that is a statically-sized array object
                    // (not itself alloc-tracked) is also accepted, without the
                    // same-function restriction -- an array's size is fixed at
                    // declaration and its name is never reassignable, so there
                    // is no reassignment hazard to sidestep (this is also why
                    // a global/static array base is fine here). A TY_VLA base
                    // has no compile-time size and is excluded by `size > 0`.
                    // An array-typed *parameter* can't reach this arm: cccc
                    // decays array parameters to TY_PTR at declaration, so
                    // `base->ty->kind` is never TY_ARRAY for one.
                    var->objsize_has_alloc      = true;
                    obj_size_mut(vm, var)->objsize_derived_from   = base;
                    obj_size_mut(vm, var)->objsize_derived_offset = base_offset;
                    obj_size_mut(vm, var)->objsize_init_assign    = expr;
                    obj_size_mut(vm, var)->objsize_decl_fn        = vm->compiler.current_fn;
                }
            }

        } else if (var->is_constexpr) {
            error_tok(vm, dn.tok, "constexpr object requires an initializer");
        }

        if (var->ty->size < 0) {
            if (vm->collect_errors &&
                error_tok_recover(vm, dn.tok, "variable has incomplete type")) {
                // Set a default size to allow parsing to continue
                var->ty->size = 1;
                continue;
            }
            error_tok(vm, dn.tok, "variable has incomplete type");
        }

        if (var->ty->kind == TY_VOID) {
            if (vm->collect_errors &&
                error_tok_recover(vm, dn.tok, "variable declared void")) {
                // Already reported earlier, just continue
                continue;
            }
            error_tok(vm, dn.tok, "variable declared void");
        }
    }

    Node *node          = new_node(vm, ND_BLOCK, tok);
    node->body          = head.next;
    node_ctl_mut(vm, node)->decl_vars      = dv.vars;
    node_ctl_mut(vm, node)->decl_var_count = dv.count;
    node->is_decl_group = true; // not a real C block scope, see the
                                // field's own comment (ast.h)
    *rest = tok->next;
    return node;
}

// A range designator replays its tokens for each index, so each expression
// under one is parsed the first time and reused after that.
static Node *init_value(VirtualMachine *vm, Token **rest, Token *tok,
                        RangeValue **shared) {
    RangeScope *scope = vm->compiler.range;
    RangeValue *value =
        scope ? hashmap_get2(&scope->values, (char *)&tok, sizeof tok) : NULL;

    if (!value) {
        if (!scope) {
            if (shared)
                *shared = NULL;
            return assign(vm, rest, tok);
        }
        value = arena_alloc(&vm->compiler.parser_arena, sizeof(RangeValue));
        memset(value, 0, sizeof(RangeValue));
        value->tok    = tok;
        value->expr   = assign(vm, &value->end, tok);
        hashmap_put2(&scope->values, (char *)&tok, sizeof tok, value);
    }

    if (shared)
        *shared = value;
    *rest = value->end;
    return value->expr;
}

static void share_value(Initializer *init, RangeValue *value) {
    if (!value)
        return;
    init->range = value;
    value->uses++;
}

// Drops the values of a subobject that a later initializer replaces.
static void reset_initializer(Initializer *init) {
    if (!init->touched)
        return;
    init->touched  = false;
    init->replaced = false;
    init->expr     = NULL;
    init->range    = NULL;
    init->mem      = NULL;

    if (!init->children)
        return;

    int len = 0;
    if (init->is_flexible) {
        len = init->len;
    } else if (init->ty->kind == TY_ARRAY) {
        len = init->ty->array_len;
    } else if (init->ty->kind == TY_STRUCT || init->ty->kind == TY_UNION) {
        for (Member *mem = type_agg(init->ty)->members; mem; mem = mem->next)
            len++;
    }
    for (int i = 0; i < len; i++)
        reset_initializer(init->children[i]);

    // The replacing list sets the length, and a VLA's ends at a NULL slot.
    if (init->is_flexible && init->len) {
        memset(init->children, 0, init->len * sizeof(Initializer *));
        init->len = 0;
    }
}

// Union members alias, so switching to one drops what it held before.
static void select_member(Initializer *init, Member *mem) {
    if (init->mem && init->mem != mem) {
        reset_initializer(init->children[mem->idx]);
        init->expr     = NULL;
        init->replaced = true;
    }
    init->mem = mem;
}

// The first member from `mem` on that takes a value: an unnamed bit-field is
// padding.
static Member *initializable_member(Member *mem) {
    while (mem && mem->is_bitfield && !mem->name)
        mem = mem->next;
    return mem;
}

static Token *skip_excess_element(VirtualMachine *vm, Token *tok) {
    if (equal(tok, "{")) {
        tok = skip_excess_element(vm, tok->next);
        return skip(vm, tok, "}");
    }

    init_value(vm, &tok, tok, NULL);
    return tok;
}

// Whether the literal at `tok` initializes `ty` as a whole. Any other array
// element type takes it as an ordinary element.
bool string_inits(VirtualMachine *vm, Type *ty, Token *tok) {
    if (ty->kind != TY_ARRAY || tok->kind != TK_STR || !is_integer(ty->base))
        return false;
    if (ty->base->kind == TY_BOOL ||
        ty->base->size != tok_lit(tok)->ty->base->size)
        error_tok(vm, tok,
                  "string literal does not match the array's element type");
    return true;
}

static void reserve_slots(VirtualMachine *vm, Initializer *init, int cap) {
    if (cap <= init->cap)
        return;
    int new_cap = MAX(cap, init->cap * 2);
    Initializer **children =
        arena_alloc(&vm->compiler.parser_arena,
                    new_cap * sizeof(Initializer *));
    memset(children, 0, new_cap * sizeof(Initializer *));
    if (init->len)
        memcpy(children, init->children, init->len * sizeof(Initializer *));
    init->children = children;
    init->cap      = new_cap;
}

// Element `idx`, extending an array whose length is not yet known.
static Initializer *array_slot(VirtualMachine *vm, Initializer *init, int idx) {
    if (!init->is_flexible)
        return init->children[idx];

    reserve_slots(vm, init, idx + 1);
    for (; init->len <= idx; init->len++)
        init->children[init->len] =
            new_initializer(vm, init->ty->base, false);
    return init->children[idx];
}

static void finish_flexible_array(VirtualMachine *vm, Initializer *init) {
    // create_lvar_init counts a VLA's elements up to a NULL slot.
    reserve_slots(vm, init, init->len + 1);
    if (init->ty->kind != TY_VLA)
        init->ty = array_completed(vm, init->ty, init->len);
    init->is_flexible = false;
}

// string-initializer = string-literal
static void string_initializer(VirtualMachine *vm, Token **rest, Token *tok,
                               Initializer *init) {
    // tok->ty->array_len includes the trailing NUL, which C drops silently
    // when the destination has exactly enough room for the string sans NUL
    // (`char a[4] = "abcd"` is legal, matching gcc/clang) -- hence the -1.
    int len = tok_lit(tok)->ty->array_len;
    if (init->is_flexible) {
        // Stays flexible, so a later initializer can change the length.
        array_slot(vm, init, len - 1);
    } else {
        if (len - 1 > init->ty->array_len)
            warn_tok(vm, tok, CCCC_WARN_EXCESS_INIT,
                     "initializer-string for array is too long (%d chars into "
                     "%d available)",
                     len - 1, init->ty->array_len);
        len = MIN(init->ty->array_len, len);
    }

    switch (init->ty->base->size) {
        case 1: {
            // Plain characters are signed on every target.
            char *str         = tok_lit(tok)->str;
            bool  is_unsigned = tok_lit(tok)->ty->base->is_unsigned;
            for (int i = 0; i < len; i++)
                init->children[i]->expr = new_num(
                    vm, is_unsigned ? (uint8_t)str[i] : (int8_t)str[i], tok);
            break;
        }
        case 2: {
            uint16_t *str = (uint16_t *)tok_lit(tok)->str;
            for (int i = 0; i < len; i++)
                init->children[i]->expr = new_num(vm, str[i], tok);
            break;
        }
        case 4: {
            uint32_t *str = (uint32_t *)tok_lit(tok)->str;
            for (int i = 0; i < len; i++)
                init->children[i]->expr = new_num(vm, str[i], tok);
            break;
        }
        default:
            unreachable();
    }

    for (int i = 0; i < len; i++)
        init->children[i]->touched = true;

    *rest = tok->next;
}

// array-designator = "[" const-expr "]"
//
// C99 added the designated initializer to the language, which allows
// programmers to move the "cursor" of an initializer to any element.
// The syntax looks like this:
//
//   int x[10] = { 1, 2, [5]=3, 4, 5, 6, 7 };
//
// `[5]` moves the cursor to the 5th element, so the 5th element of x
// is set to 3. Initialization then continues forward in order, so
// 6th, 7th, 8th and 9th elements are initialized with 4, 5, 6 and 7,
// respectively. Unspecified elements (in this case, 3rd and 4th
// elements) are initialized with zero.
//
// Nesting is allowed, so the following initializer is valid:
//
//   int x[5][10] = { [5][8]=1, 2, 3 };
//
// It sets x[5][8], x[5][9] and x[6][0] to 1, 2 and 3, respectively.
//
// Use `.fieldname` to move the cursor for a struct initializer. E.g.
//
//   struct { int a, b, c; } x = { .c=5 };
//
// The above initializer sets x.c to 5.
static int array_index(VirtualMachine *vm, Token **rest, Token *tok,
                       Initializer *init) {
    int idx = const_int_expr(vm, rest, tok);
    // A VLA takes no designators, so it keeps the bound check while growing.
    bool growing = init->is_flexible && init->ty->kind != TY_VLA;
    // INT_MAX leaves no room for the length.
    if (idx < 0 || idx == INT_MAX || (!growing && idx >= init->ty->array_len))
        error_tok(vm, *rest, "array designator index exceeds array bounds");
    return idx;
}

static void array_designator(VirtualMachine *vm, Token **rest, Token *tok,
                             Initializer *init, int *begin, int *end) {
    *begin = array_index(vm, &tok, tok->next, init);

    if (equal(tok, "...")) {
        *end = array_index(vm, &tok, tok->next, init);
        if (*end < *begin)
            error_tok(vm, tok, "array designator range [%d, %d] is empty",
                      *begin, *end);
    } else {
        *end = *begin;
    }

    *rest = skip(vm, tok, "]");
}

// struct-designator = "." ident
static Member *struct_designator(VirtualMachine *vm, Token **rest, Token *tok,
                                 Type *ty) {
    Token *start = tok;
    tok          = skip(vm, tok, ".");
    if (tok->kind != TK_IDENT)
        error_tok(vm, tok, "expected a field designator");

    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        // Anonymous struct/union member (its fields are reachable through
        // the parent's own designators, per C's anonymous-member rules).
        if ((mem->ty->kind == TY_STRUCT || mem->ty->kind == TY_UNION) &&
            !mem->name) {
            if (get_struct_member(mem->ty, tok)) {
                *rest = start;
                return mem;
            }
            continue;
        }

        // Any other nameless member (e.g. an unnamed bitfield) can't be
        // targeted by a designator; skip rather than deref a NULL name.
        if (!mem->name)
            continue;

        // Regular struct member
        if (mem->name->len == tok->len &&
            !strncmp(mem->name->loc, tok->loc, tok->len)) {
            *rest = tok->next;
            return mem;
        }
    }

    error_tok(vm, tok, "struct has no such member");
    return NULL;
}

// `name` is NULL for an anonymous member.
static void warn_override_member(VirtualMachine *vm, Token *tok, Token *name) {
    if (name)
        warn_tok(vm, tok, CCCC_WARN_OVERRIDE_INIT,
                 "initializer overrides prior initialization of '%.*s'",
                 (int)name->len, name->loc);
    else
        warn_tok(vm, tok, CCCC_WARN_OVERRIDE_INIT,
                 "initializer overrides prior initialization of a member");
}

static void warn_override_element(VirtualMachine *vm, Token *tok, int idx) {
    warn_tok(vm, tok, CCCC_WARN_OVERRIDE_INIT,
             "initializer overrides prior initialization of element [%d]", idx);
}

// Union members alias, so a designator or value for another member overrides
// the one in use.
static void warn_member_switch(VirtualMachine *vm, Token *tok,
                               Initializer *init, Member *mem) {
    if (init->mem && init->mem != mem && init->children[init->mem->idx]->touched)
        warn_override_member(vm, tok, init->mem->name);
}

// A positional `{ .a = 1, b = 3 }` is valid C (it assigns the variable `b`
// and uses the result), but when `b` names a member it is almost certainly a
// missing `.`. Parenthesizing the assignment silences it.
static void warn_member_assign(VirtualMachine *vm, Token *tok, Type *ty) {
    if (tok->kind == TK_IDENT && equal(tok->next, "=") &&
        get_struct_member(ty, tok))
        warn_tok(vm, tok, CCCC_WARN_OVERRIDE_INIT,
                 "assignment to '%.*s' in an initializer; did you mean the "
                 "designator '.%.*s ='?",
                 tok->len, tok->loc, tok->len, tok->loc);
}

static void array_initializer2(VirtualMachine *vm, Token **rest, Token *tok,
                               Initializer *init, int i);
static void struct_initializer2(VirtualMachine *vm, Token **rest, Token *tok,
                                Initializer *init, Member *mem,
                                bool continuing);
static bool designation(VirtualMachine *vm, Token **rest, Token *tok,
                        Initializer *init, bool cont);
static bool vector_initializer(VirtualMachine *vm, Token **rest, Token *tok,
                               Initializer *init);

// Applies the designation at `tok` to each element of [begin, end]. Only the
// last takes the values that follow, when `cont`.
static void range_designation(VirtualMachine *vm, Token **rest, Token *tok,
                              Initializer *init, int begin, int end,
                              bool cont) {
    bool outermost = end > begin && !vm->compiler.range;
    if (outermost) {
        vm->compiler.range =
            arena_alloc(&vm->compiler.parser_arena, sizeof(RangeScope));
        memset(vm->compiler.range, 0, sizeof(RangeScope));
    }

    for (int i = begin; i <= end; i++) {
        Initializer *slot = array_slot(vm, init, i);
        if (designation(vm, rest, tok, slot, cont && i == end))
            warn_override_element(vm, tok, i);
    }

    if (outermost) {
        hashmap_deinit(&vm->compiler.range->values);
        vm->compiler.range = NULL;
    }
}

// designation = ("[" const-expr "]" | "." ident)* "="? initializer
// `cont` lets the elements after the designated one take the values that
// follow; only the last index of a range does. True when the designation ends
// here and its value replaces an earlier one, which the caller reports.
static bool designation(VirtualMachine *vm, Token **rest, Token *tok,
                        Initializer *init, bool cont) {
    if (equal(tok, "[")) {
        if (vm->compiler.c_std < CCCC_STD_C99)
            warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                     "designated initializers are a C99 extension");
        if (init->ty->kind != TY_ARRAY)
            error_tok(vm, tok, "array index in non-array initializer");

        int begin, end;
        array_designator(vm, &tok, tok, init, &begin, &end);

        Token *tok2;
        range_designation(vm, &tok2, tok, init, begin, end, cont);
        init->touched = true;
        if (cont)
            array_initializer2(vm, rest, tok2, init, end + 1);
        else
            *rest = tok2;
        return false;
    }

    if (equal(tok, ".") && init->ty->kind == TY_STRUCT) {
        if (vm->compiler.c_std < CCCC_STD_C99)
            warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                     "designated initializers are a C99 extension");
        Token  *name = tok->next;
        Member *mem  = struct_designator(vm, &tok, tok, init->ty);
        // A member of a whole-struct value is overridden too.
        bool    partial = init->expr != NULL;
        Token  *at      = tok;
        if (designation(vm, &tok, tok, init->children[mem->idx], cont) ||
            partial)
            warn_override_member(vm, at, name);
        init->touched = true;
        if (cont)
            struct_initializer2(vm, rest, tok, init, mem->next, true);
        else
            *rest = tok;
        return false;
    }

    if (equal(tok, ".") && init->ty->kind == TY_UNION) {
        if (vm->compiler.c_std < CCCC_STD_C99)
            warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                     "designated initializers are a C99 extension");
        Token  *name = tok->next;
        Member *mem  = struct_designator(vm, &tok, tok, init->ty);
        bool    partial = init->expr != NULL;
        Token  *at      = tok;
        warn_member_switch(vm, at, init, mem);
        select_member(init, mem);
        if (designation(vm, rest, tok, init->children[mem->idx], cont) ||
            partial)
            warn_override_member(vm, at, name);
        init->touched = true;
        return false;
    }

    if (equal(tok, "."))
        error_tok(vm, tok, "field name not in struct or union initializer");

    if (equal(tok, "="))
        tok = tok->next;
    return initializer2(vm, rest, tok, init);
}

// array-initializer1 = "{" initializer ("," initializer)* ","? "}"
static void array_initializer1(VirtualMachine *vm, Token **rest, Token *tok,
                               Initializer *init) {
    tok = skip(vm, tok, "{");

    bool first         = true;
    bool warned_excess = false;

    for (int i = 0; !consume_end(rest, tok); i++) {
        if (!first)
            tok = skip(vm, tok, ",");
        first = false;

        if (equal(tok, "[")) {
            if (vm->compiler.c_std < CCCC_STD_C99)
                warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                         "designated initializers are a C99 extension");
            int begin, end;
            array_designator(vm, &tok, tok, init, &begin, &end);

            range_designation(vm, &tok, tok, init, begin, end, true);
            i = end;
            continue;
        }

        // A VLA's excess elements are caught at run time by the bounds
        // checks of -2/-3.
        if (init->is_flexible || i < init->ty->array_len) {
            Token *at = tok;
            if (initializer2(vm, &tok, tok, array_slot(vm, init, i)))
                warn_override_element(vm, at, i);
        } else {
            if (!warned_excess) {
                warned_excess = true;
                warn_tok(vm, tok, CCCC_WARN_EXCESS_INIT,
                         "excess elements in array initializer");
            }
            tok = skip_excess_element(vm, tok);
        }
    }

    // Other arrays take later designators, so initializer() finishes them.
    if (init->is_flexible && init->ty->kind == TY_VLA)
        finish_flexible_array(vm, init);
}

// array-initializer2 = initializer ("," initializer)*
static void array_initializer2(VirtualMachine *vm, Token **rest, Token *tok,
                               Initializer *init, int i) {
    int limit = init->is_flexible ? INT_MAX : init->ty->array_len;
    for (; i < limit && !is_end(tok); i++) {
        Token *start = tok;
        if (i > 0)
            tok = skip(vm, tok, ",");

        if (equal(tok, "[") || equal(tok, ".")) {
            tok = start;
            break;
        }

        Token *at = tok;
        if (initializer2(vm, &tok, tok, array_slot(vm, init, i)))
            warn_override_element(vm, at, i);
    }
    *rest = tok;

    if (init->is_flexible && init->ty->kind == TY_VLA)
        finish_flexible_array(vm, init);
}

// struct-initializer1 = "{" initializer ("," initializer)* ","? "}"
static void struct_initializer1(VirtualMachine *vm, Token **rest, Token *tok,
                                Initializer *init) {
    tok                   = skip(vm, tok, "{");

    Member *mem           = initializable_member(type_agg(init->ty)->members);
    bool    first         = true;
    bool    warned_excess = false;

    while (!consume_end(rest, tok)) {
        if (!first)
            tok = skip(vm, tok, ",");
        first = false;

        if (equal(tok, ".")) {
            if (vm->compiler.c_std < CCCC_STD_C99)
                warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                         "designated initializers are a C99 extension");
            Token *name = tok->next;
            mem         = struct_designator(vm, &tok, tok, init->ty);
            Token *at   = tok;
            if (designation(vm, &tok, tok, init->children[mem->idx], true))
                warn_override_member(vm, at, name);
            mem = initializable_member(mem->next);
            continue;
        }

        if (mem) {
            if ((vm->compiler.warnings & CCCC_WARN_DESIGNATED_INIT) &&
                init->ty->designated_init)
                warn_tok(vm, tok, CCCC_WARN_DESIGNATED_INIT,
                         "positional initialization of field in struct "
                         "declared with 'designated_init' attribute");
            warn_member_assign(vm, tok, init->ty);
            Token *at = tok;
            if (initializer2(vm, &tok, tok, init->children[mem->idx]))
                warn_override_member(vm, at, mem->name);
            mem = initializable_member(mem->next);
        } else {
            if (!warned_excess) {
                warned_excess = true;
                warn_tok(vm, tok, CCCC_WARN_EXCESS_INIT,
                         "excess elements in struct initializer");
            }
            tok = skip_excess_element(vm, tok);
        }
    }
}

// struct-initializer2 = initializer ("," initializer)*
//
// `continuing` means `tok` is at the ',' after an earlier member's value.
static void struct_initializer2(VirtualMachine *vm, Token **rest, Token *tok,
                                Initializer *init, Member *mem,
                                bool continuing) {
    bool first = !continuing;

    for (mem = initializable_member(mem); mem && !is_end(tok);
         mem = initializable_member(mem->next)) {
        Token *start = tok;

        if (!first)
            tok = skip(vm, tok, ",");
        first = false;

        if (equal(tok, "[") || equal(tok, ".")) {
            *rest = start;
            return;
        }

        if ((vm->compiler.warnings & CCCC_WARN_DESIGNATED_INIT) &&
            init->ty->designated_init)
            warn_tok(vm, tok, CCCC_WARN_DESIGNATED_INIT,
                     "positional initialization of field in struct "
                     "declared with 'designated_init' attribute");
        warn_member_assign(vm, tok, init->ty);
        Token *at = tok;
        if (initializer2(vm, &tok, tok, init->children[mem->idx]))
            warn_override_member(vm, at, mem->name);
    }
    *rest = tok;
}

static void union_initializer(VirtualMachine *vm, Token **rest, Token *tok,
                              Initializer *init) {
    // Unlike structs, union initializers take only one initializer,
    // and that initializes the first union member by default.
    // You can initialize other member using a designated initializer.
    //
    // a union initializer can still have *multiple* comma-separated
    // designators (e.g. `{.i = 1, .i = 2}` or `{.i = 1, .f = 2}`) -- valid
    // C, accepted by gcc/clang, with the last designator's member winning
    // (union members alias, so this is exactly the same "last write wins"
    // rule an already-working named/anonymous nested union reaches via
    // designation()'s TY_UNION branch above). Loop rather than parsing a
    // single designator and demanding '}' immediately after.
    if (equal(tok, "{") && equal(tok->next, ".")) {
        tok = tok->next;
        for (;;) {
            Token  *name = tok->next;
            Member *mem  = struct_designator(vm, &tok, tok, init->ty);
            Token  *at   = tok;
            warn_member_switch(vm, at, init, mem);
            select_member(init, mem);
            if (designation(vm, &tok, tok, init->children[mem->idx], true))
                warn_override_member(vm, at, name);
            if (equal(tok, ",") && equal(tok->next, ".")) {
                tok = tok->next;
                continue;
            }
            break;
        }
        consume(vm, &tok, tok, ",");
        *rest = skip(vm, tok, "}");
        return;
    }

    Member *first = initializable_member(type_agg(init->ty)->members);
    if (!first) {
        if (equal(tok, "{")) {
            tok   = skip(vm, tok->next, "}");
            *rest = tok;
            return;
        }
        error_tok(vm, tok, "empty union initializer must be empty");
    }
    if (!equal(tok, "{"))
        warn_member_switch(vm, tok, init, first);
    select_member(init, first);

    if (equal(tok, "{") && equal(tok->next, "}")) {
        *rest = tok->next->next;
        return;
    }
    if (equal(tok, "{")) {
        warn_member_assign(vm, tok->next, init->ty);
        initializer2(vm, &tok, tok->next, init->children[first->idx]);
        consume(vm, &tok, tok, ",");
        *rest = skip(vm, tok, "}");
    } else {
        warn_member_assign(vm, tok, init->ty);
        Token *at = tok;
        if (initializer2(vm, rest, tok, init->children[first->idx]))
            warn_override_member(vm, at, first->name);
    }
}

// initializer = string-initializer | array-initializer
//             | struct-initializer | union-initializer
//             | assign
// True when the value replaces an earlier one as a whole, rather than going on
// to initialize the members of this slot.
bool initializer2(VirtualMachine *vm, Token **rest, Token *tok,
                  Initializer *init) {
    cc_stack_check(vm, tok);
    bool string  = string_inits(vm, init->ty, tok);
    bool touched = init->touched;
    // A braced list or a whole string replaces the subobject.
    if (string || equal(tok, "{")) {
        reset_initializer(init);
        init->replaced = true;
    }
    init->touched = true;

    if (string) {
        string_initializer(vm, rest, tok, init);
        return touched;
    }

    // `{"abc"}`, but not `{"abc"[0], 'b'}`.
    if (equal(tok, "{") && tok->next->kind == TK_STR &&
        (equal(tok->next->next, ",") || equal(tok->next->next, "}")) &&
        string_inits(vm, init->ty, tok->next)) {
        string_initializer(vm, &tok, tok->next, init);
        if (!is_end(tok))
            warn_tok(vm, tok->next, CCCC_WARN_EXCESS_INIT,
                     "excess elements in char array initializer");
        while (!consume_end(rest, tok))
            tok = skip_excess_element(vm, skip(vm, tok, ","));
        return touched;
    }

    if (init->ty->kind == TY_ARRAY) {
        if (equal(tok, "{")) {
            array_initializer1(vm, rest, tok, init);
            return touched;
        }
        if (init->ty->is_vector) {
            return vector_initializer(vm, rest, tok, init) && touched;
        }
        array_initializer2(vm, rest, tok, init, 0);
        return false;
    }

    // VLA initialization uses same syntax as array initialization
    if (init->ty->kind == TY_VLA) {
        if (equal(tok, "{")) {
            array_initializer1(vm, rest, tok, init);
            return touched;
        }
        array_initializer2(vm, rest, tok, init, 0);
        return false;
    }

    if (init->ty->kind == TY_STRUCT) {
        if (equal(tok, "{")) {
            struct_initializer1(vm, rest, tok, init);
            return touched;
        }

        // A struct can be initialized with another struct. E.g.
        // `struct T x = y;` where y is a variable of type `struct T`.
        // Handle that case first.
        RangeValue *shared;
        Node       *expr = init_value(vm, rest, tok, &shared);
        add_type(vm, expr);
        // Eliding braces is decided by the type, so only a whole call may
        // stand for an aggregate.
        if (expr->kind != ND_MACRO_CALL)
            cc_reject_dependent(vm, expr);
        if (expr->kind == ND_MACRO_CALL || expr->ty == ty_error ||
            (expr->ty->kind == TY_STRUCT &&
             aggregate_compatible(vm, expr, init->ty))) {
            reset_initializer(init);
            init->touched = true;
            init->expr =
                cc_defer_conversion(vm, expr, init->ty, AGGR_INIT, 0);
            if (shared)
                shared->expr = init->expr;
            share_value(init, shared);
            return touched;
        }

        bool replaces = init->expr != NULL;
        if (replaces) {
            reset_initializer(init);
            init->touched  = true;
            init->replaced = true;
        }
        struct_initializer2(vm, rest, tok, init, type_agg(init->ty)->members,
                            false);
        return replaces;
    }

    if (init->ty->kind == TY_UNION) {
        if (equal(tok, "{")) {
            union_initializer(vm, rest, tok, init);
            return touched;
        }

        // A union can be initialized with another union. E.g.
        // `union T x = y;` where y is a variable or expression of type `union
        // T`. Handle that case first.
        RangeValue *shared;
        Node       *expr = init_value(vm, rest, tok, &shared);
        add_type(vm, expr);
        // Eliding braces is decided by the type, so only a whole call may
        // stand for an aggregate.
        if (expr->kind != ND_MACRO_CALL)
            cc_reject_dependent(vm, expr);
        if (expr->kind == ND_MACRO_CALL || expr->ty == ty_error ||
            (expr->ty->kind == TY_UNION &&
             aggregate_compatible(vm, expr, init->ty))) {
            reset_initializer(init);
            init->touched = true;
            init->expr =
                cc_defer_conversion(vm, expr, init->ty, AGGR_INIT, 0);
            if (shared)
                shared->expr = init->expr;
            share_value(init, shared);
            return touched;
        }

        bool replaces = init->expr != NULL;
        if (replaces) {
            reset_initializer(init);
            init->touched  = true;
            init->replaced = true;
        }
        // Otherwise, initialize the first member
        union_initializer(vm, rest, tok, init);
        return replaces;
    }

    if (equal(tok, "{") && equal(tok->next, "}")) {
        Node *zero = new_num(vm, 0, tok);
        if (init->ty->kind == TY_NULLPTR_T)
            zero->ty = ty_nullptr_t;
        init->expr = init->ty->kind == TY_NULLPTR_T
                         ? zero
                         : new_cast(vm, zero, init->ty);
        *rest      = tok->next->next;
        return touched;
    }
    if (equal(tok, "{")) {
        // An initializer for a scalar variable can be surrounded by
        // braces. E.g. `int x = {3};`. Handle that case.
        initializer2(vm, &tok, tok->next, init);
        *rest = skip(vm, tok, "}");
        return touched;
    }

    RangeValue *shared;
    init->expr = init_value(vm, rest, tok, &shared);
    if (shared && shared->bad) {
        init->expr = NULL;
        return touched;
    }
    // An accepted value is checked, and warned about, only once.
    if (!(shared && shared->uses)) {
        add_type(vm, init->expr);
        if (!check_aggregate_conversion(vm, init->expr, init->ty, tok,
                                        AGGR_INIT)) {
            init->expr = NULL;
            if (shared)
                shared->bad = true;
            return touched;
        }
        init->expr =
            cc_defer_conversion(vm, init->expr, init->ty, AGGR_INIT, 0);
        if (shared)
            shared->expr = init->expr;
    }
    share_value(init, shared);
    return touched;
}

// A vector takes a value of its own type whole, as a struct does; a scalar
// starts its elements. True when the value replaces an earlier one.
static bool vector_initializer(VirtualMachine *vm, Token **rest, Token *tok,
                               Initializer *init) {
    RangeValue *shared;
    Node       *expr = init_value(vm, rest, tok, &shared);
    add_type(vm, expr);
    if (expr->kind != ND_MACRO_CALL)
        cc_reject_dependent(vm, expr);
    if (expr->kind != ND_MACRO_CALL && !is_error_type(expr->ty) &&
        !expr->ty->is_vector) {
        bool replaces = init->expr != NULL;
        if (replaces) {
            reset_initializer(init);
            init->touched  = true;
            init->replaced = true;
        }
        array_initializer2(vm, rest, tok, init, 0);
        return replaces;
    }
    if (!check_aggregate_conversion(vm, expr, init->ty, tok, AGGR_INIT))
        return false;
    reset_initializer(init);
    init->touched = true;
    init->expr    = cc_defer_conversion(vm, expr, init->ty, AGGR_INIT, 0);
    if (shared)
        shared->expr = init->expr;
    share_value(init, shared);
    return true;
}

static Type *copy_struct_type(VirtualMachine *vm, Type *ty) {
    ty           = copy_type(vm, ty);

    Member  head = {};
    Member *cur  = &head;
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        Member *m = arena_alloc(&vm->compiler.parser_arena, sizeof(Member));
        memset(m, 0, sizeof(Member));
        *m  = *mem;
        cur = cur->next = m;
    }

    type_agg_mut(vm, ty)->members = head.next;
    return ty;
}

// The value of a struct, union or vector outside braces, where there is no
// elision: an expression of its own type.
void whole_initializer(VirtualMachine *vm, Token **rest, Token *tok,
                       Initializer *init) {
    Node *value = assign(vm, rest, tok);
    add_type(vm, value);
    if (check_aggregate_conversion(vm, value, init->ty, tok, AGGR_INIT))
        init->expr = cc_defer_conversion(vm, value, init->ty, AGGR_INIT, 0);
}

// With `construct`, `tok` is the "(" of `T(...)`.
static Initializer *initializer(VirtualMachine *vm, Token **rest, Token *tok,
                                Type *ty, Type **new_ty, bool construct) {
    Initializer *init = new_initializer(vm, ty, true);
    // A compound literal in a range's value starts its own scope.
    RangeScope *outer_range = vm->compiler.range;
    vm->compiler.range      = NULL;
    if (construct) {
        cc_construct_members(vm, rest, tok, init);
    } else if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION ||
                ty->is_vector) &&
               !equal(tok, "{")) {
        whole_initializer(vm, rest, tok, init);
    } else {
        initializer2(vm, rest, tok, init);
    }
    vm->compiler.range = outer_range;

    if (init->is_flexible && init->ty->kind == TY_ARRAY)
        finish_flexible_array(vm, init);

    if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) && ty->is_flexible) {
        ty          = copy_struct_type(vm, ty);

        Member *mem = type_agg(ty)->members;
        while (mem->next)
            mem = mem->next;
        Initializer *tail = init->children[mem->idx];
        // An untouched member keeps its declared type.
        if (tail->is_flexible && (tail->len || tail->touched))
            finish_flexible_array(vm, tail);
        mem->ty   = tail->ty;
        ty->size += mem->ty->size;

        *new_ty   = ty;
        return init;
    }

    *new_ty = init->ty;
    return init;
}

static bool is_constexpr_object_type(Type *ty) {
    if (!ty)
        return false;
    if (ty->kind == TY_FUNC || ty->kind == TY_VLA || ty->is_atomic ||
        ty->is_volatile || ty->is_restrict)
        return false;
    if (ty->kind == TY_ARRAY)
        return ty->size >= 0 && is_constexpr_object_type(ty->base);
    if (ty->kind == TY_PTR)
        return !type_has_restrict(ty);
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION) {
        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
            if (!is_constexpr_object_type(mem->ty))
                return false;
    }
    return true;
}

static void validate_constexpr_object_type(VirtualMachine *vm, Token *tok,
                                           Type *ty) {
    if (!is_constexpr_object_type(ty))
        error_tok(vm, tok,
                  "constexpr object has unsupported type or qualifiers");
}

static void constexpr_change(VirtualMachine *vm, Node *expr, Type *ty) {
    error_tok(vm, expr->tok,
              "constexpr initializer cannot be represented exactly in '%s'; "
              "%scast it if the change is intended",
              cc_type_spelling(vm, ty),
              ty->kind == TY_FLOAT && is_flonum(expr->ty)
                  ? "add an 'f' suffix or "
                  : "");
}

// Bits [from, 128) of `value` all equal `bit`.
static bool upper_bits_are(const uint64_t value[2], int from, bool bit) {
    for (int i = from; i < 128; i++)
        if ((value[i / 64] >> (i % 64) & 1) != bit)
            return false;
    return true;
}

static void check_constexpr_integer(VirtualMachine *vm, Node *expr, Type *ty,
                                    int width) {
    uint64_t value[2];
    Type     wide = {.kind = TY_BITINT, .size = 16, .align = 16,
                     .bit_width = 128};
    eval_wide(vm, expr, &wide, value);
    bool negative    = !expr->ty->is_unsigned && value[1] >> 63;
    bool is_unsigned = ty->is_unsigned || is_bool_valued(ty);
    if (is_unsigned ? negative || !upper_bits_are(value, width, false)
                    : !upper_bits_are(value, width - 1, negative))
        constexpr_change(vm, expr, ty);
}

// `ty` is a real floating type.
static void check_constexpr_real(VirtualMachine *vm, Node *expr, Type *ty,
                                 double value) {
    double kept = round_to_real_type(ty, value);
    if (kept != value && !isnan(value))
        constexpr_change(vm, expr, ty);
}

// The integer converts exactly if its significant bits fit in the mantissa.
static void check_constexpr_real_from_integer(VirtualMachine *vm, Node *expr,
                                              Type *ty) {
    uint64_t value[2];
    Type     wide = {.kind = TY_BITINT, .size = 16, .align = 16,
                     .bit_width = 128};
    eval_wide(vm, expr, &wide, value);
    if (!expr->ty->is_unsigned && value[1] >> 63) {
        value[0] = ~value[0] + 1;
        value[1] = ~value[1] + !value[0];
    }
    int low = 0, high = 127;
    while (low < 128 && !(value[low / 64] >> (low % 64) & 1))
        low++;
    while (high > low && !(value[high / 64] >> (high % 64) & 1))
        high--;
    if (low < 128 && high - low >= DBL_MANT_DIG)
        constexpr_change(vm, expr, ty);
    check_constexpr_real(vm, expr, ty, eval_double(vm, expr));
}

// C23 6.7.2: a constexpr scalar holds its initializer's exact value. `width` is
// the bits of an integer object.
static void check_constexpr_value(VirtualMachine *vm, Node *expr, Type *ty,
                                  int width) {
    Type *from = expr->ty;
    if (ty->kind == TY_PTR) {
        char **label = NULL;
        if (eval2(vm, expr, &label) || label)
            error_tok(vm, expr->tok,
                      "constexpr pointer initializer is not null");
    } else if (is_integer(ty)) {
        if (!is_integer(from))
            error_tok(vm, expr->tok,
                      "constexpr initializer of '%s' is not an integer; cast "
                      "it if the change is intended",
                      cc_type_spelling(vm, ty));
        check_constexpr_integer(vm, expr, ty, width);
    } else if (is_complex(ty) || is_flonum(ty) || is_float16(ty)) {
        Type *part = is_complex(ty) ? ty->base : ty;
        if (is_integer(from)) {
            check_constexpr_real_from_integer(vm, expr, part);
        } else if (is_complex(from)) {
            double re, im;
            eval_complex(vm, expr, &re, &im);
            check_constexpr_real(vm, expr, part, re);
            check_constexpr_real(vm, expr, part, im);
        } else if (is_flonum(from) || is_float16(from)) {
            check_constexpr_real(vm, expr, part, eval_double(vm, expr));
        }
    }
}

static bool initializer_is_constexpr(VirtualMachine *vm, Initializer *init,
                                     Type *ty, int width) {
    if (!init)
        return true;
    if (init->expr) {
        init->expr = cc_expand_const_macro_calls(vm, init->expr);
        if (!is_const_expr(vm, init->expr))
            return false;
        if (ty->kind != TY_STRUCT && ty->kind != TY_UNION) {
            add_type(vm, init->expr);
            check_constexpr_value(vm, init->expr, ty, width);
            return true;
        }
    }
    if (ty->kind == TY_ARRAY) {
        for (int i = 0; i < ty->array_len; i++)
            if (!initializer_is_constexpr(vm, init->children[i], ty->base,
                                          integer_width(ty->base)))
                return false;
        return true;
    }
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION) {
        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
            if ((ty->kind == TY_STRUCT || mem == init->mem) &&
                !initializer_is_constexpr(vm, init->children[mem->idx], mem->ty,
                                          mem->is_bitfield
                                              ? mem->bit_width
                                              : integer_width(mem->ty)))
                return false;
    }
    return true;
}

static void validate_constexpr_initializer(VirtualMachine *vm, Obj *var,
                                           Initializer *init, Token *tok) {
    validate_constexpr_object_type(vm, var->tok ? var->tok : tok, var->ty);
    if (!initializer_is_constexpr(vm, init, var->ty, integer_width(var->ty)))
        error_tok(vm, tok,
                  "constexpr initializer is not a constant expression");
    obj_init_mut(vm, var)->constexpr_init = init;
    if (init && init->expr)
        obj_init_mut(vm, var)->init_expr = init->expr;
}

static Node *init_desg_expr(VirtualMachine *vm, InitDesg *desg, Token *tok) {
    if (desg->var)
        return new_var_node(vm, desg->var, tok);

    if (desg->member) {
        Node *node =
            new_unary(vm, ND_MEMBER, init_desg_expr(vm, desg->next, tok), tok);
        node->member = desg->member;
        return node;
    }

    Node *lhs = init_desg_expr(vm, desg->next, tok);
    Node *rhs = new_num(vm, desg->idx, tok);

    return new_unary(vm, ND_DEREF, new_element_add(vm, lhs, rhs, tok), tok);
}

// Combine items[lo..hi) into a *balanced* ND_COMMA tree (height O(log n))
// rather than a left-leaning spine (height n). The comma operator is fully
// associative — `(a,b),c` and `a,(b,c)` both evaluate a,b,c left-to-right and
// yield the last value — so the shape is free to choose. A balanced shape keeps
// every recursive AST pass (add_type, gen_expr, free, ...) at O(log n) stack
// depth, so a large brace-initializer no longer overflows the C stack.
// Requires hi > lo.
static Node *balanced_comma(VirtualMachine *vm, Node **items, int lo, int hi,
                            Token *tok) {
    if (hi - lo == 1)
        return items[lo];
    int   mid = lo + (hi - lo) / 2;
    Node *l   = balanced_comma(vm, items, lo, mid, tok);
    Node *r   = balanced_comma(vm, items, mid, hi, tok);
    return new_binary(vm, ND_COMMA, l, r, tok);
}

// The right-hand side for one element of a range. The first element evaluates
// and converts the value, so side effects and warnings happen once.
static Node *range_element_value(VirtualMachine *vm, RangeValue *value,
                                 Type *ty, Token *tok) {
    if (value->tmp)
        return new_var_node(vm, value->tmp, tok);

    value->tmp = new_lvar(vm, "", 0, unqualified(vm, ty));
    return new_binary(vm, ND_COMMA,
                      new_binary(vm, ND_ASSIGN,
                                 new_var_node(vm, value->tmp, tok),
                                 value->expr, tok),
                      new_var_node(vm, value->tmp, tok), tok);
}

static Node *create_lvar_init(VirtualMachine *vm, Initializer *init, Type *ty,
                              InitDesg *desg, bool over, Token *tok);
static Node *create_lvar_init_value(VirtualMachine *vm, Initializer *init,
                                    Type *ty, InitDesg *desg, bool over,
                                    Token *tok);

// Clears a subobject inside a whole value, which the leading zero-fill of the
// object no longer covers.
static Node *zero_subobject(VirtualMachine *vm, Type *ty, InitDesg *desg,
                            Token *tok) {
    Node *lhs = init_desg_expr(vm, desg, tok);
    if (desg->member && desg->member->is_bitfield)
        return new_binary(vm, ND_ASSIGN, lhs, new_num(vm, 0, tok), tok);

    Obj  *fn   = vm->compiler.builtin_memset;
    Node *call = new_unary(vm, ND_FUNCALL, new_var_node(vm, fn, tok), tok);
    call->func_ty = fn->ty;
    call->ty      = fn->ty->return_ty;

    Node *addr = new_unary(vm, ND_ADDR, lhs, tok);
    add_type(vm, addr);
    call->args       = new_cast(vm, addr, fn->ty->params);
    call->args->next = new_cast(vm, new_num(vm, 0, tok), ty_int);
    call->args->next->next =
        new_cast(vm, new_num(vm, ty->size, tok), fn->ty->params->next->next);
    return call;
}

// Whether storing `value` into a `ty` object leaves the bytes the
// zero-fill of the enclosing aggregate already wrote.
static bool is_zero_fill(Node *value, Type *ty) {
    if (is_decimal(ty) || is_complex(ty))
        return false;
    while (value->kind == ND_CAST && value->lhs)
        value = value->lhs;
    if (value->kind != ND_NUM || is_decimal(value->ty))
        return false;
    long double fval = node_lit(value)->fval;
    return value->val == 0 && fval == 0 && !signbit(fval);
}

static Node *create_member_inits(VirtualMachine *vm, Initializer *init,
                                 Type *ty, InitDesg *desg, bool over,
                                 Token *tok) {
    if (ty->kind == TY_UNION) {
        Member *mem =
            init->mem ? init->mem : initializable_member(type_agg(ty)->members);
        if (!mem)
            return new_node(vm, ND_NULL_EXPR, tok);
        InitDesg desg2 = {desg, 0, mem};
        return create_lvar_init(vm, init->children[mem->idx], mem->ty, &desg2,
                                over, tok);
    }

    int nmem = 0;
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
        nmem++;
    if (nmem == 0)
        return new_node(vm, ND_NULL_EXPR, tok);
    Node **items = malloc((size_t)nmem * sizeof(Node *));
    if (!items)
        error_tok(vm, tok, "out of memory building struct initializer");
    int cnt = 0;
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
        InitDesg desg2 = {desg, 0, mem};
        Node    *rhs = create_lvar_init(vm, init->children[mem->idx], mem->ty,
                                        &desg2, over, tok);
        if (rhs->kind != ND_NULL_EXPR) // no-op; pre-zeroed by ND_MEMZERO
            items[cnt++] = rhs;
    }
    Node *node = cnt ? balanced_comma(vm, items, 0, cnt, tok)
                     : new_node(vm, ND_NULL_EXPR, tok);
    free(items);
    return node;
}

// `over` is set below a whole value, where unnamed parts keep its contents.
static Node *create_lvar_init(VirtualMachine *vm, Initializer *init, Type *ty,
                              InitDesg *desg, bool over, Token *tok) {
    if (over && init->replaced && !(init->expr && ty->kind != TY_STRUCT &&
                                    ty->kind != TY_UNION)) {
        Node *zero = zero_subobject(vm, ty, desg, tok);
        Node *rest = create_lvar_init_value(vm, init, ty, desg, false, tok);
        return rest->kind == ND_NULL_EXPR
                   ? zero
                   : new_binary(vm, ND_COMMA, zero, rest, tok);
    }
    return create_lvar_init_value(vm, init, ty, desg, over, tok);
}

static Node *new_memzero(VirtualMachine *vm, Obj *var, Token *tok) {
    Node *node = new_node(vm, ND_MEMZERO, tok);
    node->var  = var;
    return node;
}

// The members of an _Atomic struct or union cannot be stored one by one, so
// its value is built in a plain local and assigned whole.
static Node *create_atomic_init(VirtualMachine *vm, Initializer *init, Type *ty,
                                InitDesg *desg, bool over, Token *tok) {
    Obj     *plain      = new_lvar(vm, "", 0, unqualified(vm, ty));
    InitDesg plain_desg = {NULL, 0, NULL, plain};
    Node    *members    = create_member_inits(vm, init, plain->ty, &plain_desg,
                                              over || init->expr, tok);
    Node    *lhs        = init_desg_expr(vm, desg, tok);
    if (members->kind == ND_NULL_EXPR)
        return init->expr ? new_binary(vm, ND_ASSIGN, lhs, init->expr, tok)
                          : members;

    Node *start = init->expr ? init->expr
                  : over     ? init_desg_expr(vm, desg, tok)
                             : NULL;
    start = start ? new_binary(vm, ND_ASSIGN, new_var_node(vm, plain, tok),
                               start, tok)
                  : new_memzero(vm, plain, tok);
    Node *store = new_binary(vm, ND_ASSIGN, lhs, new_var_node(vm, plain, tok),
                             tok);
    return new_binary(vm, ND_COMMA, start,
                      new_binary(vm, ND_COMMA, members, store, tok), tok);
}

static Node *create_element_inits(VirtualMachine *vm, Initializer *init,
                                  Type *ty, InitDesg *desg, bool over,
                                  Token *tok) {
    // Collect the per-element assignments, then fold them into a balanced
    // comma tree. Implicitly-zero elements lower to ND_NULL_EXPR, which
    // emits no code (lvar_initializer already pre-zeroes the whole object
    // with a single ND_MEMZERO), so we drop them — both to avoid waste and
    // because they are exactly what makes a partial `= {0}` initialiser
    // huge. See balanced_comma /.
    if (ty->array_len <= 0)
        return new_node(vm, ND_NULL_EXPR, tok);
    Node **items = malloc((size_t)ty->array_len * sizeof(Node *));
    if (!items)
        error_tok(vm, tok, "out of memory building array initializer");
    int cnt = 0;
    for (int i = 0; i < ty->array_len; i++) {
        InitDesg desg2 = {desg, i};
        Node    *rhs   = create_lvar_init(vm, init->children[i], ty->base,
                                          &desg2, over, tok);
        if (rhs->kind != ND_NULL_EXPR)
            items[cnt++] = rhs;
    }
    Node *node = cnt ? balanced_comma(vm, items, 0, cnt, tok)
                     : new_node(vm, ND_NULL_EXPR, tok);
    free(items);
    return node;
}

static Node *create_lvar_init_value(VirtualMachine *vm, Initializer *init,
                                    Type *ty, InitDesg *desg, bool over,
                                    Token *tok) {
    // Multi-dimensional VLA: a nested row's own type is TY_VLA (e.g.
    // int v[n][m]'s outer dimension has a TY_VLA base), so a plain TY_ARRAY
    // recursion never reaches it -- this branch is what create_vla_init
    // (below) delegates to for both the outer VLA and any TY_VLA row nested
    // inside it. init->children is NULL-terminated (array_initializer1/2,
    //) rather than sized by a compile-time array_len, since a VLA's
    // element count is only known at parse time from the initializer itself.
    if (ty->kind == TY_VLA && init->children) {
        int cnt_children = 0;
        while (init->children[cnt_children])
            cnt_children++;
        if (cnt_children == 0)
            return new_node(vm, ND_NULL_EXPR, tok);
        Node **items = malloc((size_t)cnt_children * sizeof(Node *));
        if (!items)
            error_tok(vm, tok, "out of memory building VLA initializer");
        int cnt = 0;
        for (int i = 0; i < cnt_children; i++) {
            InitDesg desg2 = {desg, i};
            Node    *rhs   = create_lvar_init(vm, init->children[i], ty->base,
                                              &desg2, over, tok);
            if (rhs->kind != ND_NULL_EXPR)
                items[cnt++] = rhs;
        }
        Node *node = cnt ? balanced_comma(vm, items, 0, cnt, tok)
                         : new_node(vm, ND_NULL_EXPR, tok);
        free(items);
        return node;
    }

    if (ty->kind == TY_ARRAY && !(ty->is_vector && init->expr))
        return create_element_inits(vm, init, ty, desg, over, tok);

    if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) && ty->is_atomic)
        return create_atomic_init(vm, init, ty, desg, over, tok);

    if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) && !init->expr)
        return create_member_inits(vm, init, ty, desg, over, tok);

    if (!init->expr)
        return new_node(vm, ND_NULL_EXPR, tok);

    Node       *rhs    = init->expr;
    RangeValue *shared = init->range;
    if (shared && shared->expr == rhs && shared->uses > 1)
        rhs = range_element_value(vm, shared, ty, tok);

    // Below the root, the leading zero-fill already wrote it.
    if (!over && desg->next && ty->kind != TY_STRUCT && ty->kind != TY_UNION &&
        is_zero_fill(rhs, ty))
        return new_node(vm, ND_NULL_EXPR, tok);

    Node *lhs    = init_desg_expr(vm, desg, tok);
    Node *assign = new_binary(vm, ND_ASSIGN, lhs, rhs, tok);
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION && !ty->is_vector)
        return assign;
    Node *rest = ty->is_vector
                     ? create_element_inits(vm, init, ty, desg, true, tok)
                     : create_member_inits(vm, init, ty, desg, true, tok);
    return rest->kind == ND_NULL_EXPR
               ? assign
               : new_binary(vm, ND_COMMA, assign, rest, tok);
}

bool is_init_splice_expr(Node *expr) {
    return expr && expr->kind == ND_VAR && expr->var &&
           expr->var->is_splice_placeholder;
}

static int init_tail_count(Node *tail) {
    int n = 0;
    for (; tail; tail = tail->next)
        n++;
    return n;
}

static Member *member_at_index(Type *ty, int idx) {
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
        if (mem->idx == idx)
            return mem;
    return NULL;
}

// The k-th member that takes a value.
static Member *initializable_at(Type *ty, int k) {
    for (Member *mem = initializable_member(type_agg(ty)->members); mem;
         mem = initializable_member(mem->next))
        if (k-- == 0)
            return mem;
    return NULL;
}

static int initializable_count(Type *ty) {
    int n = 0;
    for (Member *mem = initializable_member(type_agg(ty)->members); mem;
         mem = initializable_member(mem->next))
        n++;
    return n;
}

// How many members that take a value come before member `idx`.
static int initializable_before(Type *ty, int idx) {
    int n = 0;
    for (Member *mem = initializable_member(type_agg(ty)->members);
         mem && mem->idx < idx; mem = initializable_member(mem->next))
        n++;
    return n;
}

static Node *init_lhs_at(VirtualMachine *vm, Obj *var, Type *ty, int idx,
                         Token *tok) {
    InitDesg base_desg = {NULL, 0, NULL, var};
    if (ty->kind == TY_STRUCT) {
        Member *mem = initializable_at(ty, idx);
        if (!mem)
            return NULL;
        InitDesg desg = {&base_desg, 0, mem};
        return init_desg_expr(vm, &desg, tok);
    }

    if (ty->kind == TY_ARRAY) {
        InitDesg desg = {&base_desg, idx};
        return init_desg_expr(vm, &desg, tok);
    }

    return NULL;
}

static Node *append_init_assignment(VirtualMachine *vm, Node *result, Obj *var,
                                    Type *ty, int idx, Node *rhs, Token *tok) {
    Node *lhs = init_lhs_at(vm, var, ty, idx, tok);
    if (!lhs)
        error_tok(vm, tok, "$@k initializer splice target is out of range");
    rhs->next = NULL;
    return new_binary(vm, ND_COMMA, result,
                      new_binary(vm, ND_ASSIGN, lhs, rhs, tok), tok);
}

// Called from reflection.c quote_substitute to expand ND_INIT_SPLICE nodes.
// Builds positional ND_ASSIGN chains for a splice chain plus any ordinary
// initializer tail that followed the $@k placeholder in the source template.
Node *node_expand_init_splice(VirtualMachine *vm, Node *splice, Node *chain) {
    Obj   *var          = splice->var;
    Type  *ty           = var->ty;
    Token *tok          = splice->tok;
    Node  *result       = new_node(vm, ND_NULL_EXPR, tok);
    Node  *elem         = chain;
    int    start        = node_ctl(splice)->init_start_index;
    int    splice_count = 0;
    int    tail_count   = init_tail_count(node_ctl(splice)->init_tail);

    for (Node *n = chain; n; n = n->next)
        splice_count++;

    int capacity = 0;
    if (ty->kind == TY_STRUCT) {
        capacity = initializable_count(ty);
    } else if (ty->kind == TY_ARRAY) {
        if (splice->init_inferred_array) {
            int len = start + splice_count + tail_count;
            var->ty = ty = array_completed(vm, ty, len);
        }
        capacity = ty->array_len;
    } else {
        return result;
    }

    int total = splice_count + tail_count;
    if (total < capacity - start)
        error_tok(vm, tok,
                  "$@k initializer splice: too few elements (got %d, need %d)",
                  total, capacity - start);
    if (total > capacity - start)
        error_tok(vm, tok,
                  "$@k initializer splice: too many elements (got %d, need %d)",
                  total, capacity - start);

    int idx = start;
    while (elem) {
        Node *next = elem->next;
        elem->next = NULL;
        result = append_init_assignment(vm, result, var, ty, idx++, elem, tok);
        elem   = next;
    }

    for (Node *tail = node_ctl(splice)->init_tail; tail;) {
        Node *next = tail->next;
        tail->next = NULL;
        result = append_init_assignment(vm, result, var, ty, idx++, tail, tok);
        tail   = next;
    }

    // The nodes around the splice may be typed already, and add_type() stops
    // at those.
    Obj *saved                    = vm->compiler.initializing_var;
    vm->compiler.initializing_var = var;
    add_type(vm, result);
    vm->compiler.initializing_var = saved;
    return result;
}

// Generate initialization for VLA
// Unlike create_lvar_init which uses ty->array_len, VLAs have
// runtime-determined size, so element count comes from the NULL-terminated
// init->children array built at parse time (array_initializer1/2). The
// element-count guards are duplicated ahead of the delegate call rather than
// left to create_lvar_init's own TY_VLA branch to keep create_vla_init's
// "no VLA initializer present" contract (returning NULL) unchanged for
// var_definition()'s NULL check (parse.c ~4066); create_lvar_init itself
// returns ND_NULL_EXPR, not NULL, for an empty initializer. folded the
// former hand-rolled left-leaning comma spine (which built one ND_COMMA per
// element and kept ND_NULL_EXPR children) into create_lvar_init's own
// TY_VLA branch -- this now also correctly handles a multi-dimensional VLA
// (int v[n][m] = {{1,2},{3,4}}), where ty->base is itself TY_VLA.
static Node *create_vla_init(VirtualMachine *vm, Initializer *init, Type *ty,
                             Obj *var, Token *tok) {
    if (!init || ty->kind != TY_VLA || !init->children)
        return NULL;

    int init_count = 0;
    while (init->children[init_count])
        init_count++;
    if (init_count == 0)
        return NULL;

    InitDesg desg = {NULL, 0, NULL, var};
    return create_lvar_init(vm, init, ty, &desg, false, tok);
}

// A variable definition with an initializer is a shorthand notation
// for a variable definition followed by assignments. This function
// generates assignment expressions for an initializer. For example,
// `int x[2][2] = {{6, 7}, {8, 9}}` is converted to the following
// expressions:
//
//   x[0][0] = 6;
//   x[0][1] = 7;
//   x[1][0] = 8;
//   x[1][1] = 9;
static Node *append_init_tail(Node *tail, Node *expr) {
    if (!expr)
        return tail;
    expr->next = NULL;
    if (!tail)
        return expr;
    Node *cur = tail;
    while (cur->next)
        cur = cur->next;
    cur->next = expr;
    return tail;
}

static bool build_deferred_init_splice(VirtualMachine *vm, Initializer *init,
                                       Obj *var, bool inferred_array,
                                       Token *tok, Node **out) {
    Type *ty = var->ty;
    if ((ty->kind != TY_STRUCT && ty->kind != TY_ARRAY) || !init->children)
        return false;

    int len = 0;
    if (ty->kind == TY_ARRAY) {
        len = ty->array_len;
    } else {
        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
            len++;
    }

    int   splice_idx  = -1;
    Node *placeholder = NULL;
    for (int i = 0; i < len; i++) {
        Initializer *child = init->children[i];
        if (!child || !is_init_splice_expr(child->expr))
            continue;
        if (splice_idx >= 0)
            error_tok(vm, tok, "only one $@k initializer splice is supported");
        splice_idx  = i;
        placeholder = child->expr;
    }
    if (splice_idx < 0)
        return false;

    Obj *object = var;
    if (ty->is_atomic)
        var = new_lvar(vm, "", 0, unqualified(vm, ty));

    Node    *node      = new_memzero(vm, var, tok);
    InitDesg base_desg = {NULL, 0, NULL, var};
    for (int i = 0; i < splice_idx; i++) {
        Initializer *child = init->children[i];
        if (!child)
            continue;
        InitDesg desg = {&base_desg, i};
        if (ty->kind == TY_STRUCT)
            desg.member = member_at_index(ty, i);
        Node *rhs =
            create_lvar_init(vm, child, child->ty, &desg, false, tok);
        node = new_binary(vm, ND_COMMA, node, rhs, tok);
    }

    Node *tail = NULL;
    for (int i = splice_idx + 1; i < len; i++) {
        Initializer *child = init->children[i];
        if (child && child->expr)
            tail = append_init_tail(tail, child->expr);
    }

    Node *splice                = new_node(vm, ND_INIT_SPLICE, tok);
    splice->var                 = var;
    splice->lhs                 = placeholder;
    node_ctl_mut(vm, splice)->init_tail        = tail;
    node_ctl_mut(vm, splice)->init_start_index =
        ty->kind == TY_STRUCT ? initializable_before(ty, splice_idx)
                              : splice_idx;
    splice->init_inferred_array = inferred_array;

    *out                        = new_binary(vm, ND_COMMA, node, splice, tok);
    if (object != var)
        *out = new_binary(vm, ND_COMMA, *out,
                          new_binary(vm, ND_ASSIGN,
                                     new_var_node(vm, object, tok),
                                     new_var_node(vm, var, tok), tok),
                          tok);
    return true;
}

// Whether the literal `var` is written `T(...)`, not `(T){...}`.
static bool is_construction(const Obj *var, Token *tok) {
    return var->is_compound_literal && equal(tok, "(");
}

Node *lvar_initializer(VirtualMachine *vm, Token **rest, Token *tok, Obj *var) {
    bool inferred_array = var->ty->kind == TY_ARRAY && var->ty->size < 0;
    Type        *declared_ty    = var->ty;
    bool outer_constexpr           = vm->compiler.in_constexpr_init;
    vm->compiler.in_constexpr_init = var->is_constexpr;
    Initializer *init = initializer(vm, rest, tok, var->ty, &var->ty,
                                    is_construction(var, tok));
    vm->compiler.in_constexpr_init = outer_constexpr;

    if (declared_ty != var->ty &&
        (declared_ty->kind == TY_STRUCT || declared_ty->kind == TY_UNION) &&
        declared_ty->is_flexible) {
        Member *tail = type_agg(var->ty)->members;
        while (tail->next)
            tail = tail->next;
        if (tail->ty->kind == TY_ARRAY && tail->ty->array_len > 0)
            error_tok(vm, tok,
                      "non-static initialization of a flexible array member");
    }

    if (var->is_constexpr)
        validate_constexpr_initializer(vm, var, init, tok);

    // $@k splice in compound-literal context: defer final positional lowering
    // until quote_substitute knows the caller-provided chain length.
    Node *deferred = NULL;
    if (build_deferred_init_splice(vm, init, var, inferred_array, tok,
                                   &deferred))
        return deferred;

    InitDesg desg = {NULL, 0, NULL, var};

    // If a partial initializer list is given, the standard requires that
    // unspecified elements/members are set to 0. We zero-initialize the entire
    // memory region of the variable before applying the user-supplied values.
    //
    // Only aggregates (struct/union/array) can be partially initialized, so the
    // pre-zero is needed for them alone. A scalar's single initializer always
    // fully defines its value, so create_lvar_init's assignment overwrites the
    // whole object — a leading ND_MEMZERO would be dead. Emitting it anyway is
    // not just wasteful: ND_MEMZERO lowers to MSET, which clobbers REG_A0/A2,
    // so every redundant memzero widens the call-argument clobber surface (see
    // contains_funcall in codegen.c). Restrict it to the types that need it.
    Node *rhs = create_lvar_init(vm, init, var->ty, &desg, false, tok);
    Type *t   = var->ty;
    bool  is_aggregate =
        t->kind == TY_STRUCT || t->kind == TY_UNION || t->kind == TY_ARRAY;
    if (!is_aggregate)
        return rhs;

    return new_binary(vm, ND_COMMA, new_memzero(vm, var, tok), rhs, tok);
}

// A packed member's bytes are at any address, and every target is little-endian.
static void write_buf(char *buf, uint64_t val, int sz) {
    if (sz != 1 && sz != 2 && sz != 4 && sz != 8)
        unreachable();
    memcpy(buf, &val, (size_t)sz);
}

// The storage of a _BitInt up to 64 bits wide: the bits above its width repeat
// the sign, or are 0.
static uint64_t bitint_storage(uint64_t val, const Type *ty) {
    int shift = 64 - ty->bit_width;
    return ty->is_unsigned ? val << shift >> shift
                           : (uint64_t)((int64_t)(val << shift) >> shift);
}

static void write_float(char *buf, float val) {
    memcpy(buf, &val, sizeof val);
}

static void write_double(char *buf, double val) {
    memcpy(buf, &val, sizeof val);
}

// True when a designator into a whole value rewrites the byte at `off`, so a
// relocation the value had there no longer applies.
static bool is_rewritten(Initializer *init, Type *ty, int off, bool root) {
    bool aggregate = ty->kind == TY_STRUCT || ty->kind == TY_UNION;
    if (!root && (init->replaced || init->expr))
        return true;
    if (ty->kind == TY_ARRAY) {
        int i = off / ty->base->size;
        return i < ty->array_len &&
               is_rewritten(init->children[i], ty->base, off % ty->base->size,
                            false);
    }
    if (!aggregate)
        return false;
    if (ty->kind == TY_UNION)
        return init->mem && off < init->mem->ty->size &&
               is_rewritten(init->children[init->mem->idx], init->mem->ty, off,
                            false);
    for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
        if (!mem->is_bitfield && off >= mem->offset &&
            off < mem->offset + mem->ty->size)
            return is_rewritten(init->children[mem->idx], mem->ty,
                                off - mem->offset, false);
    return false;
}

// The 0 or 1 a static bool holds. The address of an object is true.
static bool eval_bool_init(VirtualMachine *vm, Node *expr) {
    add_type(vm, expr);
    if (is_flonum(expr->ty) || is_complex(expr->ty) || is_wide_bitint(expr->ty))
        return eval_truthy(vm, expr);
    char   **label = NULL;
    uint64_t val   = eval2(vm, expr, &label);
    return label || val;
}

// Writes a bit-field's constant initializer into the aggregate at `buf`, which
// may be smaller than the field's type.
// `expr` as the initializer of a `ty`: a floating value converts to an integer
// by its type.
static Node *converted_init(VirtualMachine *vm, Node *expr, Type *ty) {
    add_type(vm, expr);
    if (is_integer(ty) && !is_bool_valued(ty) && is_floating(expr->ty))
        return new_cast(vm, expr, ty);
    return expr;
}

static void write_bitfield_init(VirtualMachine *vm, Initializer *init,
                                Member *mem, char *buf) {
    Node *expr = init->expr;
    if (!expr && !init->replaced)
        return;
    if (expr)
        expr = converted_init(vm, expr, mem->ty);
    if (mem->ty->size <= 8) {
        write_bitfield(buf, mem,
                       !expr                      ? 0
                       : is_bool_valued(mem->ty) ? eval_bool_init(vm, expr)
                                                  : eval(vm, expr));
        return;
    }
    uint64_t *value = arena_alloc(&vm->compiler.parser_arena, mem->ty->size);
    memset(value, 0, mem->ty->size);
    if (expr)
        eval_wide(vm, expr, mem->ty, value);
    __cccc_bitfield_insert((unsigned char *)buf + mem->offset, value,
                           mem->bit_offset, mem->bit_width);
}

static void finalize_macro_gvar_init(VirtualMachine *vm, Obj *var);

static void note_union_init(VirtualMachine *vm, Obj *var, Member *mem,
                            int offset) {
    ObjInit   *data = obj_init_mut(vm, var);
    UnionInit *note = arena_alloc(&vm->compiler.parser_arena, sizeof *note);
    *note           = (UnionInit){.mem = mem, .offset = offset};
    if (data->last_union)
        data->last_union->next = note;
    else
        data->unions = note;
    data->last_union = note;
}

static Relocation *write_gvar_data(VirtualMachine *vm, Obj *var,
                                   Relocation *cur, Initializer *init, Type *ty,
                                   char *buf, int offset) {
    if (init->replaced && ty->size > 0)
        memset(buf + offset, 0, ty->size);

    // A whole value is only a constant as a constexpr object or a compound
    // literal, which here is a reference to an anonymous constant global: copy
    // its bytes and relocations, then apply any designators over them. Copying
    // another object by value is rejected, as gcc and clang do.
    if (init->expr && (ty->kind == TY_STRUCT || ty->kind == TY_UNION ||
                       ty->kind == TY_ARRAY)) {
        Node        *src       = init->expr;
        Initializer *src_const = constexpr_init_for_node(src);
        if (src_const) {
            cur = write_gvar_data(vm, var, cur, src_const, ty, buf, offset);
        } else if (src->kind == ND_VAR && src->var &&
                   src->var->is_compound_literal) {
            if (src->var->has_pending_macro_init)
                finalize_macro_gvar_init(vm, src->var);
            memcpy(buf + offset, src->var->init_data, ty->size);
            for (Relocation *r = obj_init(src->var)->rel; r; r = r->next) {
                if (is_rewritten(init, ty, r->offset, true))
                    continue;
                Relocation *nr =
                    arena_alloc(&vm->compiler.parser_arena, sizeof(Relocation));
                memset(nr, 0, sizeof(Relocation));
                nr->offset = offset + r->offset;
                nr->label  = r->label;
                nr->addend = r->addend;
                cur->next  = nr;
                cur        = nr;
            }
            for (UnionInit *u = obj_init(src->var)->unions; u; u = u->next)
                note_union_init(vm, var, u->mem, offset + u->offset);
            // Fall through to the designators that override parts of it.
        } else {
            error_tok(vm, src->tok,
                      "initializer element is not a compile-time constant");
        }
    }

    if (ty->kind == TY_ARRAY) {
        int sz = ty->base->size;
        for (int i = 0; i < ty->array_len; i++)
            cur = write_gvar_data(vm, var, cur, init->children[i], ty->base,
                                  buf, offset + sz * i);
        return cur;
    }

    if (ty->kind == TY_STRUCT) {
        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
            if (mem->is_bitfield) {
                write_bitfield_init(vm, init->children[mem->idx], mem,
                                    buf + offset);
            } else {
                cur = write_gvar_data(vm, var, cur, init->children[mem->idx],
                                      mem->ty, buf, offset + mem->offset);
            }
        }
        return cur;
    }

    if (ty->kind == TY_UNION) {
        if (!init->mem)
            return cur;
        note_union_init(vm, var, init->mem, offset);
        if (init->mem->is_bitfield) {
            write_bitfield_init(vm, init->children[init->mem->idx], init->mem,
                                buf + offset);
            return cur;
        }
        return write_gvar_data(vm, var, cur, init->children[init->mem->idx],
                               init->mem->ty, buf, offset);
    }

    if (!init->expr)
        return cur;

    if (ty->kind == TY_FLOAT16) {
        uint16_t bits = cccc_f16_from_double(eval_double(vm, init->expr));
        memcpy(buf + offset, &bits, sizeof bits);
        return cur;
    }

    // A signaling NaN literal keeps its pattern; eval_double would quiet it.
    Node *lit = init->expr;
    while (lit->kind == ND_CAST)
        lit = lit->lhs;
    bool snan = lit->kind == ND_NUM && node_lit(lit)->snan &&
                (lit->ty->kind == TY_FLOAT) == (ty->kind == TY_FLOAT);

    if (ty->kind == TY_FLOAT) {
        if (snan) {
            fp_signaling_nan(buf + offset, node_lit(lit)->fval, 4);
        } else {
            write_float(buf + offset, eval_double(vm, init->expr));
        }
        return cur;
    }

    if (ty->kind == TY_DOUBLE || ty->kind == TY_LDOUBLE) {
        // TY_LDOUBLE (size 16) used to fall through to the >8-byte
        // integer scalar tail and crash write_buf. This compiler stores
        // `long double` as a plain 8-byte double everywhere else (the VM's
        // FLDR_LOCAL/FSTR_LOCAL, serialize_init_bytes's TY_LDOUBLE arm) --
        // matching that here keeps the upper 8 bytes of the slot correctly
        // zeroed (gvar_initializer memsets buf before this call) rather than
        // reading/writing past what any consumer looks at.
        if (snan) {
            fp_signaling_nan(buf + offset, node_lit(lit)->fval, 8);
        } else {
            write_double(buf + offset, eval_double(vm, init->expr));
        }
        return cur;
    }

    if (ty->kind == TY_COMPLEX) {
        // TY_COMPLEX (size 8/16/32) used to fall through to the
        // integer scalar tail and crash (or, for _Complex float at size 8,
        // silently write an eval2'd integer bit pattern into the real+imag
        // pair).: fold both parts. This compiler still has no
        // imaginary-literal syntax (`3.5if` is a parse error), but
        // `I`/`_Complex_I`/`CMPLX()` from complex.h desugar to
        // `__cccc_cmplx(...)` (an ND_COMPLEX node), which eval_complex now
        // folds -- so `static double _Complex z = 3.0 + 4.0*I;` is a
        // constant expression. The imaginary half is written at
        // `offset + ty->base->size` (the same real-then-imag contiguous
        // layout complex_part_offset() uses in codegen).
        double real = 0, imag = 0;
        eval_complex(vm, init->expr, &real, &imag);
        int part = ty->base ? ty->base->size : 8;
        if (ty->base && ty->base->kind == TY_FLOAT) {
            write_float(buf + offset, real);
            write_float(buf + offset + part, imag);
        } else {
            write_double(buf + offset, real);
            write_double(buf + offset + part, imag);
        }
        return cur;
    }

    if (is_decimal(ty))
        error_tok(vm, init->expr->tok,
                  "a _Decimal initializer is lowered as written, so it is only "
                  "supported on a variable of that type");

    init->expr = converted_init(vm, init->expr, ty);

    if (is_integer(ty) && ty->size > 8) {
        // __int128 / _BitInt(65..128). A relocation (the address
        // of a global +/- an offset) can't be represented in a wide integer
        // slot; eval_wide_node has no ND_ADDR/ND_LABEL_VAL arm, so an
        // attempt to initialize a wide integer that way falls through to
        // its default case and reports "not a compile-time constant"
        // cleanly instead of silently mis-evaluating.
        uint64_t *wide = arena_alloc(&vm->compiler.parser_arena, ty->size);
        memset(wide, 0, ty->size);
        eval_wide(vm, init->expr, ty, wide);
        memcpy(buf + offset, wide, ty->size);
        return cur;
    }

    if (is_bool_valued(ty)) {
        write_buf(buf + offset, eval_bool_init(vm, init->expr), ty->size);
        return cur;
    }

    char   **label = NULL;
    uint64_t val   = eval2(vm, init->expr, &label);

    if (!label) {
        write_buf(buf + offset,
                  ty->kind == TY_BITINT ? bitint_storage(val, ty) : val,
                  ty->size);
        return cur;
    }

    Relocation *rel =
        arena_alloc(&vm->compiler.parser_arena, sizeof(Relocation));
    memset(rel, 0, sizeof(Relocation));
    rel->offset = offset;
    rel->label  = label;
    rel->addend = val;
    cur->next   = rel;
    return cur->next;
}

// Calls fn on every slot of an initializer tree that holds an expression, in
// the order write_gvar_data visits them.
static void each_init_expr(Initializer *init, Type *ty,
                           void (*fn)(Initializer *, Type *, void *),
                           void *ctx) {
    if (init->expr)
        fn(init, ty, ctx);
    if (!init->children)
        return;
    if (ty->kind == TY_ARRAY) {
        for (int i = 0; i < ty->array_len; i++)
            each_init_expr(init->children[i], ty->base, fn, ctx);
    } else if (ty->kind == TY_STRUCT) {
        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
            each_init_expr(init->children[mem->idx], mem->ty, fn, ctx);
    } else if (ty->kind == TY_UNION && init->mem) {
        each_init_expr(init->children[init->mem->idx], init->mem->ty, fn, ctx);
    }
}

// Whether `expr` is a compound literal whose own data is not written yet.
static bool is_pending_literal(const Node *expr) {
    return expr && expr->kind == ND_VAR && expr->var &&
           expr->var->is_compound_literal && expr->var->has_pending_macro_init;
}

static void note_macro_call(Initializer *init, Type *ty, void *ctx) {
    if (cc_expr_contains_macro_call(init->expr) ||
        is_pending_literal(init->expr))
        *(bool *)ctx = true;
}

static bool init_has_macro_call(Initializer *init, Type *ty) {
    bool found = false;
    each_init_expr(init, ty, note_macro_call, &found);
    return found;
}

typedef struct SlotCheck SlotCheck;
struct SlotCheck {
    SlotCheck *next;
    Node      *expr;
    Type      *ty;
};

typedef struct {
    VirtualMachine *vm;
    HashMap         seen; // Node *, which a range designator repeats
    SlotCheck      *first, **last;
} InitCheck;

static void collect_slot_check(Initializer *init, Type *ty, void *ctx) {
    InitCheck *c = ctx;
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION || ty->is_vector ||
        hashmap_get2(&c->seen, (char *)&init->expr, sizeof init->expr))
        return;
    hashmap_put2(&c->seen, (char *)&init->expr, sizeof init->expr, c);
    SlotCheck *slot = arena_alloc(&c->vm->compiler.parser_arena, sizeof *slot);
    *slot           = (SlotCheck){.expr = init->expr, .ty = ty};
    *c->last        = slot;
    c->last         = &slot->next;
}

// Reports what assigning each slot would: a static-storage initializer is
// written out as data, so no assignment checks it. An error leaves by
// longjmp, so the table is gone before the first check.
static void check_static_init(VirtualMachine *vm, Initializer *init,
                              Type *ty) {
    InitCheck c = {.vm = vm};
    c.last      = &c.first;
    each_init_expr(init, ty, collect_slot_check, &c);
    hashmap_deinit(&c.seen);
    for (SlotCheck *slot = c.first; slot; slot = slot->next) {
        add_type(vm, slot->expr);
        warn_implicit_conversion(vm, slot->expr, slot->ty, slot->expr->tok);
    }
}

typedef struct {
    Node  **out;
    int     capacity, count;
    HashMap seen; // Node *, which a range designator repeats
} InitExprs;

static void collect_init_expr(Initializer *init, Type *ty, void *ctx) {
    InitExprs *list = ctx;
    if (hashmap_get2(&list->seen, (char *)&init->expr, sizeof init->expr))
        return;
    hashmap_put2(&list->seen, (char *)&init->expr, sizeof init->expr, list);
    if (list->count < list->capacity)
        list->out[list->count] = init->expr;
    list->count++;
}

int cc_var_init_exprs(Obj *var, Node **out, int capacity) {
    if (!obj_init(var)->written)
        return 0;
    InitExprs list = {.out = out, .capacity = capacity};
    each_init_expr(obj_init(var)->written, var->ty, collect_init_expr, &list);
    hashmap_deinit(&list.seen);
    return list.count;
}

static void keep_written_init(VirtualMachine *vm, Obj *var,
                              Initializer *init) {
    if (vm->compiler.comptime.macro_fns &&
        !vm->compiler.comptime.in_macro_mode)
        obj_init_mut(vm, var)->written = init;
}

// Slots of one range designator share an expression, which expands once.
typedef struct {
    VirtualMachine *vm;
    HashMap         expanded; // original Node * -> expansion
} InitExpansion;

static void expand_init_expr(Initializer *init, Type *ty, void *ctx) {
    InitExpansion *ex = ctx;
    Node *done = hashmap_get2(&ex->expanded, (char *)&init->expr,
                              sizeof init->expr);
    if (!done) {
        done = cc_eager_expand_macro_call(ex->vm, init->expr);
        hashmap_put2(&ex->expanded, (char *)&init->expr, sizeof init->expr,
                     done);
    }
    init->expr = done;
}

// Initializers for global variables are evaluated at compile-time and
// embedded to .data section. This function serializes Initializer
// objects to a flat byte array. It is a compile error if an
// initializer list contains a non-constant expression.
//
// Exception: if an initializer expression contains an ND_MACRO_CALL,
// serialization is deferred to cc_finalize_macro_gvar_inits (called from
// cc_expand_macros after all macros have been compiled and expanded).
// See.
void gvar_initializer(VirtualMachine *vm, Token **rest, Token *tok, Obj *var) {
    // See in_const_gvar_init's declaration: any compound literal
    // parsed while this is set resolves to an anonymous constant global
    // rather than an auto-storage local, regardless of lexical scope.
    bool prev_in_const_gvar_init    = vm->compiler.in_const_gvar_init;
    vm->compiler.in_const_gvar_init = true;
    bool outer_constexpr            = vm->compiler.in_constexpr_init;
    vm->compiler.in_constexpr_init  = var->is_constexpr;
    Initializer *init = initializer(vm, rest, tok, var->ty, &var->ty,
                                    is_construction(var, tok));
    vm->compiler.in_constexpr_init  = outer_constexpr;
    vm->compiler.in_const_gvar_init = prev_in_const_gvar_init;

    // For constexpr variables, save the initializer expression for compile-time
    // evaluation
    if (var->is_constexpr)
        validate_constexpr_initializer(vm, var, init, tok);

    // If an initializer expression contains a macro call, defer
    // write_gvar_data to cc_finalize_macro_gvar_inits (after cc_expand_macros).
    // This avoids premature compile_all_macros which would break ^^symbol
    // forward-reference lookups in other comptime functions.
    if (!var->is_constexpr && init_has_macro_call(init, var->ty)) {
        // Temporarily borrow constexpr_init (unused for non-constexpr vars) to
        // store the pending Initializer tree. constexpr_init_for_node() guards
        // on is_constexpr before reading this field, so there is no conflict.
        obj_init_mut(vm, var)->constexpr_init         = init;
        var->has_pending_macro_init = true;
        return;
    }

    check_static_init(vm, init, var->ty);
    keep_written_init(vm, var, init);

    Relocation head = {};
    char      *buf  = arena_alloc(&vm->compiler.parser_arena, var->ty->size);
    memset(buf, 0, var->ty->size);
    // A decimal is not folded: the serializer prints the initializer
    // expression as written.
    if (is_decimal(var->ty) && init->expr) {
        obj_init_mut(vm, var)->init_expr = init->expr;
    } else {
        write_gvar_data(vm, var, &head, init, var->ty, buf, 0);
        obj_set_rel(vm, var, head.next);
    }
    var->init_data = buf;
}

// Finalize global variable initializers that were deferred because an
// expression in them contained an ND_MACRO_CALL (see gvar_initializer above).
// Called from cc_expand_macros after compile_all_macros and the AST transform
// passes complete, so all macros are compiled and all symbols are defined.
void cc_finalize_macro_gvar_inits(VirtualMachine *vm, Obj *prog) {
    if (!vm || !prog)
        return;
    for (Obj *var = prog; var; var = var->next)
        if (var->has_pending_macro_init)
            finalize_macro_gvar_init(vm, var);
}

static void finalize_macro_gvar_init(VirtualMachine *vm, Obj *var) {
    Initializer *init = (Initializer *)obj_init(var)->constexpr_init;
    InitExpansion ex  = {.vm = vm};
    each_init_expr(init, var->ty, expand_init_expr, &ex);
    hashmap_deinit(&ex.expanded);
    check_static_init(vm, init, var->ty);
    keep_written_init(vm, var, init);
    // Serialize the expanded expression to .data.
    Relocation head = {};
    char      *buf  = arena_alloc(&vm->compiler.parser_arena, var->ty->size);
    memset(buf, 0, var->ty->size);
    write_gvar_data(vm, var, &head, init, var->ty, buf, 0);
    var->init_data = buf;
    obj_set_rel(vm, var, head.next);
    // Clear the temporary storage.
    var->has_pending_macro_init = false;
    if (obj_init(var)->constexpr_init)
        obj_init_mut(vm, var)->constexpr_init = NULL;
}

HashMap        typename_map;
pthread_once_t typename_map_once = PTHREAD_ONCE_INIT;

void init_typename_map(void) {
    static char *kw[] = {
        "void",        "_Bool",         "char",         "short",
        "int",         "long",          "struct",       "union",
        "typedef",     "enum",          "static",       "extern",
        "_Alignas",    "signed",        "unsigned",     "const",
        "volatile",    "auto",          "register",     "restrict",
        "__auto_type", "__restrict",    "__restrict__", "_Noreturn",   "__declspec",
        "float",       "double",        "typeof",       "typeof_unqual", "__typeof",    "__typeof__",
        "inline",      "_Thread_local", "__thread",     "_Atomic",
        "constexpr",   "__block",       "_Complex",     "_Imaginary",
        "_BitInt",     "_Decimal32",    "_Decimal64",   "_Decimal128",
        "__int128",    "_Float16",      "__int128_t",   "__uint128_t",
    };

    for (int i = 0; i < sizeof(kw) / sizeof(*kw); i++)
        hashmap_put_borrowed(&typename_map, kw[i], (void *)1);
}
