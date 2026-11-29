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

// Scope/state management and AST-node construction helpers shared by every
// stage of the parser: scope push/pop and lookup (variables, tags,
// typedefs, macros), custom-attribute plumbing, and the new_*() node/Obj
// constructors.

#include "./parse_internal.h"

int align_to(int n, int align) {
    return (int)(((long long)n + align - 1) / align * align);
}

// Return the TestFnRecord for this name if it is a negative test, else NULL.
// A negative test has either error_pat or expect_compile_error set.
TestFnRecord *find_neg_test_record(VirtualMachine *vm, const char *name) {
    if (!name)
        return NULL;
    for (TestFnRecord *r = vm->compiler.test_fns; r; r = r->next)
        if ((r->error_pat || r->expect_compile_error) &&
            strcmp(r->name, name) == 0)
            return r;
    return NULL;
}

// Folds one return= operand to an integer or floating constant.
static void resolve_ret_operand(VirtualMachine *vm, Token *expr, RetKind *kind,
                                int64_t *out_i, double *out_f) {
    Token *tok    = expr;
    int    errors = vm->error_count;
    Node  *node   = cc_expand_const_macro_calls(vm, conditional(vm, &tok, tok));
    if (vm->error_count != errors) { // already reported; avoid a second error
        *kind  = RET_INT;
        *out_i = 0;
        return;
    }
    if (tok->kind != TK_EOF)
        error_tok(vm, tok, "return= takes a single value");
    add_type(vm, node);
    bool is_ptr = node->ty &&
                  (node->ty->kind == TY_PTR || node->ty->kind == TY_NULLPTR_T);
    if (!(is_integer(node->ty) || is_flonum(node->ty) || is_ptr) ||
        !is_const_expr(vm, node))
        error_tok(vm, expr,
                  "return= operand is not an integer, floating or null "
                  "pointer constant expression");
    if (is_ptr) {
        if (eval(vm, node) != 0)
            error_tok(vm, expr,
                      "only a null pointer can be asserted for a pointer");
        *kind  = RET_INT;
        *out_i = 0;
    } else if (is_flonum(node->ty)) {
        *kind  = RET_FLOAT;
        *out_f = eval_double(vm, node);
    } else {
        *kind  = RET_INT;
        *out_i = eval(vm, node);
    }
}

// Spells a literal's type for diagnostics: `Pt` or `struct Pt`.
static void ret_type_spelling(Token *tok, char *buf, size_t cap) {
    if (equal(tok, "struct") || equal(tok, "union"))
        snprintf(buf, cap, "%.*s %.*s", tok->len, tok->loc, tok->next->len,
                 tok->next->loc);
    else
        snprintf(buf, cap, "%.*s", tok->len, tok->loc);
}

// The struct or union type named by a `(struct|union TAG)` or `(TYPEDEF)`
// literal prefix.
static Type *resolve_ret_literal_type(VirtualMachine *vm, Token *tok) {
    char name[160];
    ret_type_spelling(tok, name, sizeof(name));
    Type *ty;
    if (equal(tok, "struct") || equal(tok, "union")) {
        ty = find_tag(vm, tok->next);
        if (!ty)
            error_tok(vm, tok, "'%s' is not declared", name);
    } else {
        ty = find_typedef(vm, tok);
        if (!ty)
            error_tok(vm, tok, "'%s' is not a typedef name", name);
    }
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        error_tok(vm, tok, "'%s' is not a struct or union type", name);
    if (tok->next && (equal(tok, "struct") || equal(tok, "union")) &&
        (ty->kind == TY_UNION) != equal(tok, "union"))
        error_tok(vm, tok, "'%s' names a %s", name,
                  ty->kind == TY_UNION ? "union" : "struct");
    return ty;
}

// Type of the member `name`, looking through anonymous members.
static Type *ret_member_type(Type *ty, const char *name) {
    size_t n = strlen(name);
    for (Member *m = type_agg(ty)->members; m; m = m->next) {
        if (!m->name) {
            if (m->ty->kind == TY_STRUCT || m->ty->kind == TY_UNION) {
                Type *found = ret_member_type(m->ty, name);
                if (found)
                    return found;
            }
            continue;
        }
        if (m->name->len == n && strncmp(m->name->loc, name, n) == 0)
            return m->ty;
    }
    return NULL;
}

// Names what a list initialises, for diagnostics: the literal's type prefix,
// else the type's tag, else the member or array element holding the list.
static void ret_list_subject(Type *ty, Token *type_tok, const char *member,
                             char *buf, size_t cap) {
    char name[160];
    if (type_tok) {
        ret_type_spelling(type_tok, name, sizeof(name));
        snprintf(buf, cap, "'%s'", name);
    } else if (type_agg(ty)->struct_tag) {
        Token *tag = type_agg(ty)->struct_tag;
        snprintf(buf, cap, "'%s %.*s'",
                 ty->kind == TY_UNION ? "union" : "struct", tag->len, tag->loc);
    } else if (member) {
        snprintf(buf, cap, "member '%s'", member);
    } else {
        snprintf(buf, cap, "the array element");
    }
}

// Resolves pending operands and checks each typed nested literal against the
// member or element it initialises, and each designator against the members of
// the type. `ty` is the type the list initialises (NULL when unknown); `lit`
// is the literal's type prefix (NULL for a bare list) and `member` the
// designator of the member holding the list (NULL for an array element).
static void resolve_ret_fields(VirtualMachine *vm, TestRetField *f, Type *ty,
                               Token *lit, const char *member) {
    for (; f; f = f->next) {
        Type *slot = NULL;
        if (ty && ty->kind == TY_ARRAY) {
            if (f->name) {
                char subject[200];
                ret_list_subject(ty, lit, member, subject, sizeof(subject));
                error_tok(vm, f->name_tok,
                          "a member designator '%s' does not apply to %s",
                          f->name, subject);
            }
            slot = ty->base;
        } else if (ty && f->name) {
            slot = ret_member_type(ty, f->name);
            if (!slot) {
                char subject[200];
                ret_list_subject(ty, lit, member, subject, sizeof(subject));
                error_tok(vm, f->name_tok, "%s has no member named '%s'",
                          subject, f->name);
            }
        }

        if (f->kind == RET_STRUCT) {
            Type *sub_ty = slot;
            if (f->type_tok) {
                sub_ty = resolve_ret_literal_type(vm, f->type_tok);
                if (slot && !is_compatible(sub_ty, slot)) {
                    char name[160];
                    ret_type_spelling(f->type_tok, name, sizeof(name));
                    if (f->name)
                        error_tok(vm, f->type_tok,
                                  "'%s' does not match the type of member '%s'",
                                  name, f->name);
                    error_tok(vm, f->type_tok,
                              "'%s' does not match the type of the array "
                              "element",
                              name);
                }
            }
            if (sub_ty && sub_ty->kind != TY_STRUCT &&
                sub_ty->kind != TY_UNION && sub_ty->kind != TY_ARRAY)
                sub_ty = NULL;
            resolve_ret_fields(vm, f->val.sub, sub_ty, f->type_tok, f->name);
        } else if (f->kind == RET_PENDING) {
            RetKind kind;
            int64_t i = 0;
            double  d = 0.0;
            resolve_ret_operand(vm, f->val.expr, &kind, &i, &d);
            f->kind = kind;
            if (kind == RET_FLOAT)
                f->val.f = d;
            else
                f->val.i = i;
        }
    }
}

// A compound-literal return= needs a struct or union return type, and its
// `(struct|union TAG)` or `(TYPEDEF)` prefix must name that type.
static void check_ret_literal_type(VirtualMachine *vm, TestFnRecord *r,
                                   Type *return_ty) {
    if (!return_ty ||
        (return_ty->kind != TY_STRUCT && return_ty->kind != TY_UNION))
        error_tok(vm, r->ret_lit_tok,
                  "a compound-literal return= needs a struct or union return "
                  "type");
    Type *ty = resolve_ret_literal_type(vm, r->ret_type_tok);
    if (!is_compatible(ty, return_ty)) {
        char name[160];
        ret_type_spelling(r->ret_type_tok, name, sizeof(name));
        error_tok(vm, r->ret_type_tok,
                  "'%s' does not match the function's return type", name);
    }
}

// Resolves the return= operands of the tests named `name` against the file
// scope as it stands. Must run outside any negative-test error collection.
void resolve_test_returns(VirtualMachine *vm, const char *name,
                          Type *return_ty) {
    Scope *saved = vm->compiler.scope;
    for (TestFnRecord *r = vm->compiler.test_fns; r; r = r->next) {
        if (r->ret_kind != RET_PENDING && r->ret_kind != RET_STRUCT)
            continue;
        if (strcmp(r->name, name) != 0)
            continue;
        Scope *file = saved;
        while (file->next)
            file = file->next;
        vm->compiler.scope = file;
        if (r->ret_kind == RET_PENDING) {
            RetKind kind;
            int64_t i = 0;
            double  d = 0.0;
            resolve_ret_operand(vm, r->ret_expr, &kind, &i, &d);
            if (kind == RET_INT && i != 0 && return_ty &&
                return_ty->kind == TY_PTR)
                error_tok(vm, r->ret_expr,
                          "only a null pointer can be asserted for a pointer");
            r->ret_kind = kind;
            if (kind == RET_FLOAT)
                r->ret_expect.ret_float = d;
            else
                r->ret_expect.ret_int = i;
            r->ret_expr = NULL;
        } else {
            check_ret_literal_type(vm, r, return_ty);
            resolve_ret_fields(vm, r->ret_expect.ret_fields, return_ty,
                               r->ret_type_tok, NULL);
        }
        vm->compiler.scope = saved;
    }
}

int align_down(int n, int align) {
    return align_to(n - align + 1, align);
}

Scope *new_scope(VirtualMachine *vm) {
    Scope *sc = arena_alloc(&vm->compiler.parser_arena, sizeof(Scope));
    memset(sc, 0, sizeof(Scope));
    sc->owned_next          = vm->compiler.all_scopes;
    vm->compiler.all_scopes = sc;
    return sc;
}

void enter_scope(VirtualMachine *vm) {
    Scope *sc          = new_scope(vm);
    sc->next           = vm->compiler.scope;
    vm->compiler.scope = sc;
}

bool type_has_restrict(Type *ty) {
    for (; ty; ty = ty->base) {
        if (ty->is_restrict)
            return true;
    }
    return false;
}

char *obj_display_name(Obj *var) {
    return var->display_name ? var->display_name : var->name;
}

void warn_deprecated_use(VirtualMachine *vm, Token *tok, char *name,
                         char *message) {
    if (message)
        warn_tok(vm, tok, CCCC_WARN_DEPRECATED, "'%s' is deprecated: %s", name,
                 message);
    else
        warn_tok(vm, tok, CCCC_WARN_DEPRECATED, "'%s' is deprecated", name);
}

Type *type_after_deprecated_use(VirtualMachine *vm, Type *ty) {
    Type *copy           = copy_type(vm, ty);
    copy->is_deprecated  = false;
    type_attrs_mut(vm, copy)->deprecated_msg = NULL;
    return copy;
}

static void warn_unused_scope(VirtualMachine *vm, Scope *sc) {
    for (VarScopeNode *node = sc->vars; node; node = node->next) {
        Obj *var = node->var;
        if (!var || !var->is_local_symbol || !var->tok || var->is_used ||
            var->is_maybe_unused)
            continue;
        warn_tok(vm, var->tok, CCCC_WARN_UNUSED, "unused %s '%s'",
                 var->is_param ? "parameter" : "variable",
                 obj_display_name(var));
    }
}

void free_scope_maps(Scope *sc) {
    hashmap_deinit_borrowed(&sc->var_map);
    hashmap_deinit_borrowed(&sc->tag_map);
    hashmap_deinit_borrowed(&sc->overloads);
}

void leave_scope(VirtualMachine *vm) {
    warn_unused_scope(vm, vm->compiler.scope);
    free_scope_maps(vm->compiler.scope);
    vm->compiler.scope = vm->compiler.scope->next;
}

VarScope *scope_find_var(Scope *sc, char *name, int name_len) {
    if (sc->var_map.buckets)
        return hashmap_get2(&sc->var_map, name, name_len);
    for (VarScopeNode *node = sc->vars; node; node = node->next)
        if (node->name_len == name_len &&
            strncmp(node->name, name, name_len) == 0)
            return (VarScope *)node;
    return NULL;
}

VarScope *find_var(VirtualMachine *vm, Token *tok) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        VarScope *vs = NULL;
        if (sc == vm->compiler.tmpl_anchor && vm->compiler.tmpl_bindings)
            vs = scope_find_var(vm->compiler.tmpl_bindings, tok->loc, tok->len);
        if (!vs)
            vs = scope_find_var(sc, tok->loc, tok->len);
        if (vs)
            return vs;
    }
    return NULL;
}

void warn_if_shadowing(VirtualMachine *vm, Token *tok) {
    if (!tok || !vm->compiler.current_fn || !vm->compiler.scope)
        return;

    for (Scope *sc = vm->compiler.scope->next; sc; sc = sc->next) {
        VarScope *node = scope_find_var(sc, tok->loc, tok->len);
        if (!node)
            continue;
        if (node->var && !node->var->is_function)
            warn_tok(vm, tok, CCCC_WARN_SHADOW,
                     "declaration of '%.*s' shadows an outer variable",
                     tok->len, tok->loc);
        return;
    }
}

// Find a macro function by name
MacroFn *find_macro_fn(VirtualMachine *vm, Token *tok) {
    for (MacroFn *pm = vm->compiler.macro_fns; pm; pm = pm->next) {
        if (pm->is_macro_entry && strlen(pm->name) == tok->len &&
            strncmp(pm->name, tok->loc, tok->len) == 0) {
            return pm;
        }
    }
    return NULL;
}

MacroFn *find_attribute_macro(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.in_macro_mode)
        return NULL;
    if (!tok || (tok->kind != TK_IDENT && tok->kind != TK_KEYWORD))
        return NULL;
    for (MacroFn *pm = vm->compiler.macro_fns; pm; pm = pm->next) {
        if (!pm->is_attribute_handler || !pm->attribute_name)
            continue;
        if (strlen(pm->attribute_name) == tok->len &&
            strncmp(pm->attribute_name, tok->loc, tok->len) == 0)
            return pm;
    }
    return NULL;
}

void append_custom_attr(VirtualMachine *vm, CustomAttrUse **list,
                        Token *name_tok, Node *args, int arg_count) {
    if (!list || !name_tok)
        return;
    CustomAttrUse *use =
        arena_alloc(&vm->compiler.parser_arena, sizeof(CustomAttrUse));
    memset(use, 0, sizeof(CustomAttrUse));
    use->name      = arena_strndup(vm, name_tok->loc, name_tok->len);
    use->tok       = name_tok;
    use->args      = args;
    use->arg_count = arg_count;

    if (!*list) {
        *list = use;
        return;
    }
    CustomAttrUse *tail = *list;
    while (tail->next)
        tail = tail->next;
    tail->next = use;
}

static Token *skip_paren_group(VirtualMachine *vm, Token *tok) {
    tok       = skip(vm, tok, "(");
    int depth = 1;
    while (tok && tok->kind != TK_EOF && depth > 0) {
        if (equal(tok, "("))
            depth++;
        else if (equal(tok, ")"))
            depth--;
        tok = tok->next;
    }
    return tok;
}

static Token *skip_c23_attr_group(Token *tok) {
    if (!equal(tok, "[") || !tok->next || !equal(tok->next, "["))
        return tok;
    tok = tok->next->next;
    while (tok && tok->kind != TK_EOF) {
        if (equal(tok, "]") && tok->next && equal(tok->next, "]"))
            return tok->next->next;
        tok = tok->next;
    }
    return tok;
}

bool is_decl_start(VirtualMachine *vm, Token *tok) {
    for (;;) {
        if (equal(tok, "__attribute__")) {
            Token *p = tok->next;
            if (!p || !equal(p, "(") || !p->next || !equal(p->next, "("))
                return false;
            p = skip_paren_group(vm, p);
            if (!p)
                return false;
            tok = p;
            continue;
        }
        if (equal(tok, "[") && tok->next && equal(tok->next, "[")) {
            tok = skip_c23_attr_group(tok);
            continue;
        }
        if (tok && tok->kind == TK_IDENT && tok->next && equal(tok->next, ":"))
            return false;
        return is_typename(vm, tok);
    }
}

// A type-name may open with GNU attributes: `(__attribute__((x)) int)v`.
bool is_type_name_start(VirtualMachine *vm, Token *tok) {
    while (equal(tok, "__attribute__")) {
        Token *p = tok->next;
        if (!p || !equal(p, "(") || !p->next || !equal(p->next, "("))
            return false;
        tok = skip_paren_group(vm, p);
        if (!tok)
            return false;
    }
    return is_typename(vm, tok);
}

Token *parse_custom_attr_args(VirtualMachine *vm, Token *name_tok, Token *tok,
                              Node **args, int *arg_count) {
    *args      = NULL;
    *arg_count = 0;
    if (!equal(tok, "("))
        return tok;

    if (vm->compiler.in_type_lookahead)
        return skip_paren_group(vm, tok);

    tok = tok->next;
    // A parameter's default is re-parsed at each call, where the earlier
    // parameters do not exist.
    bool saved_in_default = vm->compiler.in_param_default;
    vm->compiler.in_param_default =
        vm->compiler.proto_params > 0 && equal(name_tok, "default");
    Node  head = {};
    Node *cur  = &head;
    while (!equal(tok, ")")) {
        if (cur != &head)
            tok = skip(vm, tok, ",");
        Node *arg = assign(vm, &tok, tok);
        cur = cur->next = arg;
        (*arg_count)++;
    }
    vm->compiler.in_param_default = saved_in_default;
    *args = head.next;
    return tok->next;
}

static void run_custom_attrs(VirtualMachine *vm, CustomAttrUse *attrs,
                             AttrTargetKind kind, char *name, Type *ty,
                             Obj *obj, Token *tok, Member *mem, Type *owner,
                             int param_index) {
    // Serialize/Deserialize and the enum-string builders call memcpy/strcmp,
    // which the runtime TU may not declare.
    if (attrs && !vm->compiler.no_comptime)
        __builtin_ensure_string_h_decls();
    for (CustomAttrUse *use = attrs; use; use = use->next) {
        MacroFn *pm = NULL;
        for (MacroFn *m = vm->compiler.macro_fns; m; m = m->next) {
            if (m->is_attribute_handler && m->attribute_name &&
                !strcmp(m->attribute_name, use->name)) {
                pm = m;
                break;
            }
        }
        if (!pm && !strcmp(use->name, "default"))
            continue;
        if (!pm)
            error_tok(vm, use->tok, "undefined custom attribute '%s'",
                      use->name);

        AttrTarget *target =
            arena_alloc(&vm->compiler.parser_arena, sizeof(AttrTarget));
        memset(target, 0, sizeof(AttrTarget));
        target->kind = kind;
        target->name = name;
        target->ty   = ty;
        target->obj  = obj;
        target->tok  = tok ? tok : use->tok;
        target->mem   = mem;
        target->owner = owner;
        target->param_index = param_index;
        cc_execute_attribute_macro(vm, pm, use->tok, target, use->args,
                                   use->arg_count);
    }
}

bool has_custom_attrs(Type *ty, VarAttr *attr) {
    return (ty && type_attrs(ty)->custom_attrs) || (attr && attr->custom_attrs);
}

void run_decl_custom_attrs(VirtualMachine *vm, Type *ty, VarAttr *attr,
                           AttrTargetKind kind, char *name, Type *target_ty,
                           Obj *obj, Token *tok) {
    reject_member_initializers(vm, ty ? ty : target_ty,
                               attr ? attr->custom_attrs : NULL);
    run_pending_member_attrs(vm);
    if (attr && attr->custom_attrs)
        run_custom_attrs(vm, attr->custom_attrs, kind, name, target_ty, obj,
                         tok, NULL, NULL, 0);
    if (ty && type_attrs(ty)->custom_attrs)
        run_custom_attrs(vm, type_attrs(ty)->custom_attrs, kind, name,
                         target_ty, obj, tok, NULL, NULL, 0);
}

CustomAttrUse *clone_custom_attr_list(VirtualMachine *vm, CustomAttrUse *src) {
    CustomAttrUse *head = NULL, **tail = &head;
    for (; src; src = src->next) {
        CustomAttrUse *use =
            arena_alloc(&vm->compiler.parser_arena, sizeof(CustomAttrUse));
        *use      = *src;
        use->next = NULL;
        *tail     = use;
        tail      = &use->next;
    }
    return head;
}

void queue_member_attrs(VirtualMachine *vm, Member *mem, Type *owner) {
    if (vm->compiler.current_fn)
        error_tok(vm, mem->custom_attrs->tok,
                  "custom attributes on members are only supported in "
                  "file-scope structs and unions");
    PendingMemberAttrs *p =
        arena_alloc(&vm->compiler.parser_arena, sizeof(PendingMemberAttrs));
    p->mem   = mem;
    p->owner = owner;
    if (vm->compiler.pending_member_attrs_tail)
        vm->compiler.pending_member_attrs_tail->next = p;
    else
        vm->compiler.pending_member_attrs = p;
    vm->compiler.pending_member_attrs_tail = p;
}

// Runs the handlers of every queued member. Called once the enclosing
// file-scope declaration is complete, so layout is final and a handler never
// runs inside a half-parsed struct.
void run_pending_member_attrs(VirtualMachine *vm) {
    // A handler compiles the comptime program, whose own parse reaches this
    // again: only the outermost drain runs handlers.
    if (vm->compiler.in_macro_mode || vm->compiler.draining_member_attrs)
        return;
    vm->compiler.draining_member_attrs = true;
    while (vm->compiler.pending_member_attrs) {
        PendingMemberAttrs *p             = vm->compiler.pending_member_attrs;
        vm->compiler.pending_member_attrs = p->next;
        if (!p->next)
            vm->compiler.pending_member_attrs_tail = NULL;
        char *name = p->mem->name ? arena_strndup(vm, p->mem->name->loc,
                                                  p->mem->name->len)
                                  : NULL;
        run_custom_attrs(vm, p->mem->custom_attrs, ATTR_TARGET_MEMBER, name,
                         p->mem->ty, NULL,
                         p->mem->name ? p->mem->name : p->mem->tok, p->mem,
                         p->owner, 0);
    }
    vm->compiler.draining_member_attrs = false;
}

static bool attrs_have(CustomAttrUse *list, const char *name);

void queue_param_attrs(VirtualMachine *vm, Type *params, Token *tok) {
    PendingParamAttrs *p =
        arena_alloc(&vm->compiler.parser_arena, sizeof(PendingParamAttrs));
    p->params                        = params;
    p->tok                           = tok;
    p->next                          = vm->compiler.pending_param_attrs;
    vm->compiler.pending_param_attrs = p;
}

// Gives the unnamed parameters of fn's canonical type the names a later
// declaration of the function writes, so keyed arguments can name them.
void merge_param_names(Obj *fn, Type *decl_ty) {
    if (fn->ty == decl_ty)
        return;
    Type *cp = fn->ty->params;
    for (Type *p = decl_ty->params; p && cp; p = p->next, cp = cp->next)
        if (!cp->param_name && p->param_name)
            cp->param_name = p->param_name;
}

// Takes the queued attributes of `decl_ty`'s parameter list for the function
// `fn` it declares, and merges them onto fn's canonical type. A parameter's
// attribute is written on one declaration only; later declarations inherit it.
void claim_param_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty) {
    PendingParamAttrs **pp = &vm->compiler.pending_param_attrs;
    while (*pp && (*pp)->params != decl_ty->params)
        pp = &(*pp)->next;
    if (!*pp)
        return;
    *pp         = (*pp)->next;

    Type *canon = fn->ty;
    if (canon == decl_ty)
        return;
    Type *cp = canon->params;
    for (Type *p = decl_ty->params; p; p = p->next) {
        CustomAttrUse *uses = type_attrs(p)->custom_attrs;
        if (uses && !cp)
            error_tok(vm, uses->tok,
                      "parameter attributes need a prior declaration with a "
                      "parameter list");
        for (CustomAttrUse *use = uses; use; use = use->next)
            if (attrs_have(type_attrs(cp)->custom_attrs, use->name))
                error_tok(vm, use->tok,
                          "parameter attribute '@%s' is already given on an "
                          "earlier declaration of '%s'",
                          use->name, fn->name);
        if (uses)
            append_custom_attr_list(&type_attrs_mut(vm, cp)->custom_attrs,
                                    clone_custom_attr_list(vm, uses));
        cp = cp ? cp->next : NULL;
    }
}

// Runs the handlers of the attributes written on `decl_ty`'s parameters, once
// claim_param_attrs has merged them onto fn's canonical type.
void run_param_custom_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty) {
    if (vm->compiler.in_macro_mode || vm->compiler.draining_member_attrs)
        return;
    // A handler's comptime program parses declarations of its own.
    vm->compiler.draining_member_attrs = true;
    Type *cp                           = fn->ty->params;
    int   index                        = 0;
    for (Type *p = decl_ty->params; p && cp;
         p = p->next, cp = cp->next, index++) {
        CustomAttrUse *uses = type_attrs(p)->custom_attrs;
        if (!uses)
            continue;
        char *name = cp->param_name ? arena_strndup(vm, cp->param_name->loc,
                                                    cp->param_name->len)
                                    : NULL;
        run_custom_attrs(vm, uses, ATTR_TARGET_PARAM, name, cp, NULL,
                         cp->param_name ? cp->param_name : uses->tok, NULL,
                         fn->ty, index);
    }
    vm->compiler.draining_member_attrs = false;
}

// A parameter list still queued once its file-scope declaration is complete
// belongs to something other than a function declaration.
void reject_stray_param_attrs(VirtualMachine *vm) {
    PendingParamAttrs *p = vm->compiler.pending_param_attrs;
    if (!p)
        return;
    vm->compiler.pending_param_attrs = NULL;
    error_tok(vm, p->tok,
              "custom attributes on parameters are only supported on a "
              "function declaration at file scope");
}

bool attribute_handler_exists(VirtualMachine *vm, const char *name) {
    for (MacroFn *m = vm->compiler.macro_fns; m; m = m->next)
        if (m->is_attribute_handler && m->attribute_name &&
            !strcmp(m->attribute_name, name))
            return true;
    return false;
}

void append_member_init_attr(VirtualMachine *vm, CustomAttrUse **list,
                             Token *eq_tok, Node *value) {
    CustomAttrUse *use =
        arena_alloc(&vm->compiler.parser_arena, sizeof(CustomAttrUse));
    memset(use, 0, sizeof(CustomAttrUse));
    use->name      = "default";
    use->tok       = eq_tok;
    use->args      = value;
    use->arg_count = 1;
    append_custom_attr_list(list, use);
}

void error_member_init_needs_ctor(VirtualMachine *vm, Token *eq_tok,
                                  Type *owner) {
    const char *kind = owner->kind == TY_UNION ? "union" : "struct";
    Token      *tag  = type_agg(owner)->struct_tag;
    if (tag)
        error_tok(vm, eq_tok,
                  "member initializer needs @ctor on %s '%.*s' (add @ctor, or "
                  "use @default only with @ctor)",
                  kind, tag->len, tag->loc);
    error_tok(vm, eq_tok,
              "member initializer needs @ctor on an anonymous %s (add @ctor, "
              "or use @default only with @ctor)",
              kind);
}

static bool attrs_have(CustomAttrUse *list, const char *name) {
    for (; list; list = list->next)
        if (!strcmp(list->name, name))
            return true;
    return false;
}

// Whether `owner` is `target` or an anonymous struct/union flattened into it.
static bool owner_reaches(Type *target, Type *owner) {
    if (target == owner ||
        (type_agg(target)->members &&
         type_agg(target)->members == type_agg(owner)->members))
        return true;
    if (target->kind != TY_STRUCT && target->kind != TY_UNION)
        return false;
    for (Member *m = type_agg(target)->members; m; m = m->next)
        if (!m->name && (m->ty->kind == TY_STRUCT || m->ty->kind == TY_UNION) &&
            owner_reaches(m->ty, owner))
            return true;
    return false;
}

// A member initializer stands for @default, which only `@ctor` on the owning
// struct gives a meaning to. `target` is the declaration being finished
// (NULL when it carries no attributes), `decl_attrs` the attributes written
// on it.
void reject_member_initializers(VirtualMachine *vm, Type *target,
                                CustomAttrUse *decl_attrs) {
    if (vm->compiler.in_macro_mode || vm->compiler.draining_member_attrs)
        return;
    bool has_ctor =
        target && (attrs_have(decl_attrs, "ctor") ||
                   attrs_have(type_attrs(target)->custom_attrs, "ctor"));
    for (PendingMemberAttrs *p = vm->compiler.pending_member_attrs; p;
         p                     = p->next)
        if (p->mem->init_tok && !(has_ctor && owner_reaches(target, p->owner)))
            error_member_init_needs_ctor(vm, p->mem->init_tok, p->owner);
}

// Ticket #619: generic programmatic attribute application for AST-generated
// Objs. Parses attr_text as though it appeared in [[attr_text]] in source and
// applies it to fn. Handles mode attrs (test/build/build_target/…), standard
// C23/GNU attrs, and custom @attrs.
void cc_apply_attr_to_fn(VirtualMachine *vm, Obj *fn, const char *attr_text,
                         Token *site_tok) {
    if (!vm || !fn || !fn->name || !attr_text)
        return;

    // cccc::comptime cannot be applied retroactively — the fn is already
    // compiled.
    if (strstr(attr_text, "comptime"))
        error_tok(vm, site_tok,
                  "cccc::comptime cannot be applied via AddAttribute");

    // Synthesize "[[attr_text]]\nvoid fn_name(void);\n" so the mode-attr
    // scanner can find the function name by looking ahead past "]]\n".
    size_t buf_len = strlen(attr_text) + strlen(fn->name) + 32;
    char  *buf     = malloc(buf_len);
    snprintf(buf, buf_len, "[[%s]]\nvoid %s(void);\n", attr_text, fn->name);
    Token *toks = tokenize_string(vm, "<add-attribute>", buf);
    free(buf);

    // Fix up error locations to point at the macro call site.
    if (site_tok) {
        for (Token *t = toks; t && t->kind != TK_EOF; t = t->next) {
            t->file    = site_tok->file;
            t->line_no = site_tok->line_no;
        }
    }

    // Try mode attributes (test/build/build_target/test_setup/test_teardown).
    // emit_scan=true: register records but do NOT re-extract as a comptime
    // function.
    Token *tok_ptr = toks;
    if (try_extract_attr_macro(vm, &tok_ptr, /*emit_scan=*/true)) {
        resolve_test_returns(vm, fn->name, fn->ty ? fn->ty->return_ty : NULL);
        return;
    }

    // Try standard C23 / GNU attributes.  Both parsers fill a VarAttr and
    // advance past the attribute syntax; custom @attrs land in
    // VarAttr.custom_attrs.
    VarAttr attr  = {0};
    Token  *after = toks;
    if (equal(after, "[") && after->next && equal(after->next, "["))
        after = c23_attribute_list(vm, after, NULL, &attr);
    else if (equal(after, "__attribute__"))
        after = attribute_list(vm, after, NULL, &attr);

    bool has_std = attr.is_maybe_unused || attr.is_deprecated ||
                   attr.is_noreturn || attr.is_nodiscard || attr.is_pure ||
                   attr.is_func_const || attr.format_style || attr.cleanup_fn ||
                   attr.align > 0 || attr.operator_sym || attr.method_of;
    bool has_custom = attr.custom_attrs != NULL;

    if (!has_std && !has_custom)
        error_tok(vm, site_tok ? site_tok : toks,
                  "AddAttribute: unrecognized attribute '%s'", attr_text);

    if (has_std) {
        fn->ty = apply_var_attrs_to_type(vm, fn->ty, &attr);
        if (attr.align > 0)
            fn->align = attr.align;
        if (type_attrs(fn->ty)->operator_sym)
            register_operator(vm, fn, fn->ty, site_tok);
        if (type_attrs(fn->ty)->method_of)
            register_method(vm, fn, fn->ty, site_tok);
    }
    if (has_custom)
        run_decl_custom_attrs(vm, NULL, &attr, ATTR_TARGET_FUNCTION, fn->name,
                              fn->ty, fn, site_tok);
}

void append_custom_attr_list(CustomAttrUse **dst, CustomAttrUse *src) {
    if (!dst || !src)
        return;
    if (!*dst) {
        *dst = src;
        return;
    }
    CustomAttrUse *tail = *dst;
    while (tail->next)
        tail = tail->next;
    tail->next = src;
}

static Type *find_tag_scan(VirtualMachine *vm, Token *tok) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        if (sc->tag_map.buckets) {
            TagScopeNode *node = hashmap_get2(&sc->tag_map, tok->loc, tok->len);
            if (node)
                return node->ty;
        } else {
            for (TagScopeNode *node = sc->tags; node; node = node->next) {
                if (node->name_len == tok->len &&
                    strncmp(node->name, tok->loc, tok->len) == 0)
                    return node->ty;
            }
        }
    }
    return NULL;
}

Type *find_tag(VirtualMachine *vm, Token *tok) {
    Type *ty = find_tag_scan(vm, tok);
    if (ty)
        return ty;

    // #894: on a miss during the comptime parse, ask the demand-driven
    // declaration index to splice a matching struct/union/enum tag in, then
    // retry once. Note find_tag_in_current_scope (below) -- the redefinition
    // check -- is deliberately NOT hooked; splicing must never make a fresh
    // declaration look like a collision with something not actually there
    // yet.
    if ((vm->compiler.in_macro_mode || vm->compiler.comptime_splice_active) &&
        tok->kind == TK_IDENT && cc_comptime_resolve_tag(vm, tok))
        return find_tag_scan(vm, tok);

    return NULL;
}

Type *find_tag_in_current_scope(VirtualMachine *vm, Token *tok) {
    Scope *sc = vm->compiler.scope;
    if (!sc)
        return NULL;
    if (sc->tag_map.buckets) {
        TagScopeNode *node = hashmap_get2(&sc->tag_map, tok->loc, tok->len);
        return node ? node->ty : NULL;
    }
    for (TagScopeNode *node = sc->tags; node; node = node->next)
        if (node->name_len == tok->len &&
            strncmp(node->name, tok->loc, tok->len) == 0)
            return node->ty;
    return NULL;
}

VarScope *find_var_in_current_scope(VirtualMachine *vm, char *name,
                                    int name_len) {
    Scope *sc = vm->compiler.scope;
    return sc ? scope_find_var(sc, name, name_len) : NULL;
}

Node *new_node(VirtualMachine *vm, NodeKind kind, Token *tok) {
    Node *node = arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
    memset(node, 0, sizeof(Node));
    node->kind = kind;
    node->tok  = tok;
    return node;
}

#define NODE_GROUP_MUT(fn, field, T)                                           \
    T *fn(VirtualMachine *vm, Node *n) {                                       \
        if (!n->field) {                                                       \
            n->field = arena_alloc(&vm->compiler.parser_arena, sizeof(T));     \
            memset(n->field, 0, sizeof(T));                                    \
        }                                                                      \
        return n->field;                                                       \
    }
NODE_GROUP_MUT(node_ctl_mut, ctl, NodeCtl)
NODE_GROUP_MUT(node_chk_mut, chk, NodeChk)
NODE_GROUP_MUT(node_atom_mut, atom, NodeAtom)
NODE_GROUP_MUT(node_asm_mut, asmx, NodeAsm)
NODE_GROUP_MUT(node_lit_mut, lit, NodeLit)
NODE_GROUP_MUT(node_misc_mut, misc, NodeMisc)
#undef NODE_GROUP_MUT

// Copies *src over *dst, giving dst its own copy of every group.
void node_assign(VirtualMachine *vm, Node *dst, const Node *src) {
    *dst = *src;
#define DUP(field, mut)                                                        \
    if (src->field) {                                                          \
        dst->field    = NULL;                                                  \
        *mut(vm, dst) = *src->field;                                           \
    }
    DUP(ctl, node_ctl_mut)
    DUP(chk, node_chk_mut)
    DUP(atom, node_atom_mut)
    DUP(asmx, node_asm_mut)
    DUP(lit, node_lit_mut)
    DUP(misc, node_misc_mut)
#undef DUP
}

#define OBJ_GROUP_MUT(fn, field, T)                                            \
    T *fn(VirtualMachine *vm, Obj *o) {                                        \
        if (!o->field) {                                                       \
            o->field = arena_alloc(&vm->compiler.parser_arena, sizeof(T));     \
            memset(o->field, 0, sizeof(T));                                    \
        }                                                                      \
        return o->field;                                                       \
    }
OBJ_GROUP_MUT(obj_attr_mut, ext_attr, ObjAttr)
OBJ_GROUP_MUT(obj_fn_mut, ext_fn, ObjFn)
OBJ_GROUP_MUT(obj_size_mut, ext_size, ObjSize)
OBJ_GROUP_MUT(obj_init_mut, ext_init, ObjInit)
OBJ_GROUP_MUT(obj_blk_mut, ext_blk, ObjBlk)
OBJ_GROUP_MUT(obj_chk_mut, ext_chk, ObjChk)
#undef OBJ_GROUP_MUT

// Setters that allocate the group only when the value changes.
#define OBJ_SETTER(fn, mut, group, field, T)                                   \
    void fn(VirtualMachine *vm, Obj *o, T value) {                             \
        if (group(o)->field != value)                                          \
            mut(vm, o)->field = value;                                         \
    }
OBJ_SETTER(obj_set_asm_label, obj_attr_mut, obj_attr, asm_label, char *)
OBJ_SETTER(obj_set_deprecated_msg, obj_attr_mut, obj_attr, deprecated_msg,
           char *)
OBJ_SETTER(obj_set_rel, obj_init_mut, obj_init, rel, Relocation *)
#undef OBJ_SETTER

// Copies *src over *dst, giving dst its own copy of every group.
void obj_assign(VirtualMachine *vm, Obj *dst, const Obj *src) {
    *dst = *src;
#define DUP(field, mut)                                                        \
    if (src->field) {                                                          \
        dst->field = NULL;                                                     \
        *mut(vm, dst) = *src->field;                                           \
    }
    DUP(ext_attr, obj_attr_mut)
    DUP(ext_fn, obj_fn_mut)
    DUP(ext_size, obj_size_mut)
    DUP(ext_init, obj_init_mut)
    DUP(ext_blk, obj_blk_mut)
    DUP(ext_chk, obj_chk_mut)
#undef DUP
}

Node *node_clone(VirtualMachine *vm, const Node *src) {
    Node *dst = arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
    node_assign(vm, dst, src);
    return dst;
}

Node *new_binary(VirtualMachine *vm, NodeKind kind, Node *lhs, Node *rhs,
                 Token *tok) {
    Node *node = new_node(vm, kind, tok);
    node->lhs  = lhs;
    node->rhs  = rhs;
    return node;
}

Node *new_unary(VirtualMachine *vm, NodeKind kind, Node *expr, Token *tok) {
    Node *node = new_node(vm, kind, tok);
    node->lhs  = expr;
    return node;
}

Node *new_num(VirtualMachine *vm, int64_t val, Token *tok) {
    Node *node = new_node(vm, ND_NUM, tok);
    node->val  = val;
    node->ty   = ty_int;
    return node;
}

Node *new_long(VirtualMachine *vm, int64_t val, Token *tok) {
    Node *node = new_node(vm, ND_NUM, tok);
    node->val  = val;
    node->ty   = ty_long;
    return node;
}

Node *new_ulong(VirtualMachine *vm, long val, Token *tok) {
    Node *node = new_node(vm, ND_NUM, tok);
    node->val  = val;
    node->ty   = ty_ulong;
    return node;
}

Node *new_complex_node(VirtualMachine *vm, Node *real, Node *imag, Type *ty,
                       Token *tok) {
    Node *node = new_node(vm, ND_COMPLEX, tok);
    node->lhs  = real;
    node->rhs  = imag;
    node->ty   = ty;
    return node;
}

// See node_is_cleanup_decl().
Node *new_cleanup_decl(VirtualMachine *vm, Obj *var, Token *tok) {
    Node *node =
        new_unary(vm, ND_EXPR_STMT, new_node(vm, ND_NULL_EXPR, tok), tok);
    node->var          = var;
    node_ctl_mut(vm, node)->cleanup_open = var;
    return node;
}

// Moves the open point from the marker (NULL for a VLA, which has none) to the
// declaration's last node, so a pause inside the initializer owes no handler.
void cleanup_open_after(VirtualMachine *vm, Obj *var, Node *marker,
                        Node *last) {
    if (marker)
        node_ctl_mut(vm, marker)->cleanup_open = NULL;
    node_ctl_mut(vm, last)->cleanup_open = var;
}

Node *new_var_node(VirtualMachine *vm, Obj *var, Token *tok) {
    Node *node = new_node(vm, ND_VAR, tok);
    node->var  = var;
    return node;
}

Node *new_vla_ptr(VirtualMachine *vm, Obj *var, Token *tok) {
    Node *node = new_node(vm, ND_VLA_PTR, tok);
    node->var  = var;
    return node;
}

// A condition or logical operand must have a value; a void call does not.
void require_value(VirtualMachine *vm, Node *node) {
    add_type(vm, node);
    if (node->ty && node->ty->kind == TY_VOID)
        error_tok(vm, node->tok, "void value not ignored as it ought to be");
}

Node *new_cast(VirtualMachine *vm, Node *expr, Type *ty) {
    add_type(vm, expr);
    cc_overload_reject(vm, expr);
    if (expr->ty && expr->ty->kind == TY_VOID && ty && ty->kind != TY_VOID)
        error_tok(vm, expr->tok, "void value not ignored as it ought to be");
    // A scalar splats in the vector's element type, so `float4 + 1` converts
    // the int first.
    if (ty && is_vector(ty) && expr->ty && !is_vector(expr->ty) &&
        (is_integer(expr->ty) || is_flonum(expr->ty)))
        expr = new_cast(vm, expr, ty->base);
    Node *node = arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
    memset(node, 0, sizeof(Node));
    node->kind = ND_CAST;
    node->tok  = expr->tok;
    node->lhs  = expr;
    node->ty   = copy_type(vm, ty);
    return node;
}

// #1155: VarScope (parse_internal.h) is a prefix-layout view of
// VarScopeNode (cccc.h) -- every allocation below allocates a VarScopeNode
// and hands back a VarScope* cast of it. This pins that invariant at
// compile time so the two can never drift again the way #1095 let them
// (see VarScopeNode's own doc comment for what that corrupted).
static_assert(offsetof(VarScopeNode, name) == sizeof(VarScope),
              "VarScope must be a layout prefix of VarScopeNode (they are "
              "cast between; see VarScopeNode's doc comment in cccc.h)");

VarScope *push_scope(VirtualMachine *vm, char *name, int name_len) {
    VarScopeNode *node =
        arena_alloc(&vm->compiler.parser_arena, sizeof(VarScopeNode));
    memset(node, 0, sizeof(VarScopeNode));
    node->name               = name;
    node->name_len           = name_len;
    node->next               = vm->compiler.scope->vars;
    vm->compiler.scope->vars = node;
    hashmap_put2_borrowed(&vm->compiler.scope->var_map, name, name_len, node);
    return (VarScope *)node;
}

// True when `tok` was written in an included file rather than a command-line
// input (see TypeNameRecord.from_include for what that gates). A `<quote>`
// pseudo-file template and a file using cccc-only routing syntax never count.
bool token_is_from_include(VirtualMachine *vm, Token *tok) {
    bool is_quote_pseudo_file = tok && tok->file && tok->file->name &&
                                strcmp(tok->file->name, "<quote>") == 0;
    return tok && tok->file && !is_quote_pseudo_file &&
           !cc_file_is_command_line_input(vm, tok->file->name) &&
           !cc_file_is_cccc_only(vm, tok->file->name);
}

// decl_tok is the token the name/tag was declared at, used to tell whether
// this declaration came from an #include (see TypeNameRecord.from_include in
// cccc.h). NULL is treated as "not from an include" (the synthetic-token
// callers, if any are added later, should prefer always_emit instead).
void record_type_name(VirtualMachine *vm, Type *ty, char *name, int name_len,
                      bool is_tag, Token *decl_tok) {
    if (!ty || !name || name_len <= 0)
        return;

    TypeNameRecord *rec =
        arena_alloc(&vm->compiler.parser_arena, sizeof(TypeNameRecord));
    memset(rec, 0, sizeof(TypeNameRecord));
    rec->ty       = ty;
    rec->name     = name;
    rec->name_len = name_len;
    rec->owner_fn = vm->compiler.current_fn;
    rec->is_tag   = is_tag;
    // #896: a type declared in a file whose contents (directly or
    // transitively) use cccc-only routing syntax is never treated as
    // from_include -- serialize_program.c's native-backend re-emission filter
    // suppresses the raw #include of such a file, so its own definition
    // has to be serialized normally instead of relying on that #include
    // to supply it to the downstream compiler.
    // #1006: was `decl_tok->file != vm->compiler.primary_file`, which only
    // ever names input_files[0] (cc_preprocess/linker.c pin primary_file to
    // the *first* input file forever) -- so a typedef/struct/enum written
    // in input_files[1..N] (a non-primary translation unit) was wrongly
    // treated as header-supplied and its definition dropped from
    // -c=native/-m output, even though nothing actually supplies it (its
    // own TU's directives were never replayed either -- see the matching
    // preprocess.c fix). cc_file_is_command_line_input() is the same test
    // #1002 already established for serialize_program.c's function passes.
    // #1034: __builtin_quote's Quote() wrapper (reflection.c) tokenizes its
    // template string under the fixed pseudo-filename "<quote>" -- unlike
    // tokenize_private_header()'s "<implicit-reflection.h>"/"<building.h>"/
    // "<testing.h>" (a real on-disk header, just re-tokenized under a tag
    // instead of resolved by path; genuinely from_include, must stay
    // suppressed here) there is no backing file at all for a Quote()d
    // template -- no downstream #include could ever supply this
    // definition. A struct/union/enum whose tag is only ever declared
    // inside a Quote()d template (the file-scope ND_BLOCK splice path,
    // macros.c) was wrongly treated as from_include and its definition
    // suppressed entirely, leaving every reference to the tag an
    // incomplete-type error. Matched by exact name, not a "<...>" prefix
    // (tried first; wrongly caught tokenize_private_header's real headers
    // too and undid #892's AttrTarget/opaque-handle-collision fix).
    rec->from_include = token_is_from_include(vm, decl_tok);
    rec->file_path = decl_tok && decl_tok->file ? decl_tok->file->name : NULL;
    rec->in_system_header =
        decl_tok && decl_tok->file && decl_tok->file->is_system_header;
    rec->next               = vm->compiler.type_names;
    vm->compiler.type_names = rec;
}

// #1010: marks the most-recently-created TypeNameRecord for `ty` as having
// been recorded at a real definition (see TypeNameRecord.defines_type,
// cccc.h). Only meaningful called immediately after the record_type_name()
// call it's marking -- a no-op if type_names' head isn't that record (e.g.
// record_type_name() itself declined to create one, ty/name were NULL).
void mark_last_type_name_as_definition(VirtualMachine *vm, Type *ty) {
    if (vm->compiler.type_names && vm->compiler.type_names->ty == ty)
        vm->compiler.type_names->defines_type = true;
}

Initializer *new_initializer(VirtualMachine *vm, Type *ty, bool is_flexible) {
    Initializer *init =
        arena_alloc(&vm->compiler.parser_arena, sizeof(Initializer));
    memset(init, 0, sizeof(Initializer));
    init->ty = ty;

    if (ty->kind == TY_ARRAY) {
        if (is_flexible && ty->size < 0) {
            init->is_flexible = true;
            return init;
        }

        init->children = arena_alloc(&vm->compiler.parser_arena,
                                     ty->array_len * sizeof(Initializer *));
        memset(init->children, 0, ty->array_len * sizeof(Initializer *));
        for (int i = 0; i < ty->array_len; i++)
            init->children[i] = new_initializer(vm, ty->base, false);
        return init;
    }

    // GNU vector_size vector (TY_VECTOR): one child per lane, keyed on
    // vec_len like the TY_ARRAY case above (tracker #713).
    if (ty->kind == TY_VECTOR) {
        init->children =
            arena_alloc(&vm->compiler.parser_arena,
                        type_arr(ty)->vec_len * sizeof(Initializer *));
        memset(init->children, 0,
               type_arr(ty)->vec_len * sizeof(Initializer *));
        for (int i = 0; i < type_arr(ty)->vec_len; i++)
            init->children[i] = new_initializer(vm, ty->base, false);
        return init;
    }

    // VLA initialization: treat like flexible array - will be sized during
    // parsing
    if (ty->kind == TY_VLA) {
        init->is_flexible = true;
        return init;
    }

    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION) {
        // Count the number of struct members.
        int len = 0;
        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next)
            len++;

        init->children = arena_alloc(&vm->compiler.parser_arena,
                                     len * sizeof(Initializer *));
        memset(init->children, 0, len * sizeof(Initializer *));

        for (Member *mem = type_agg(ty)->members; mem; mem = mem->next) {
            if (is_flexible && ty->is_flexible && !mem->next) {
                Initializer *child = arena_alloc(&vm->compiler.parser_arena,
                                                 sizeof(Initializer));
                memset(child, 0, sizeof(Initializer));
                child->ty                = mem->ty;
                child->is_flexible       = true;
                init->children[mem->idx] = child;
            } else {
                init->children[mem->idx] = new_initializer(vm, mem->ty, false);
            }
        }
        return init;
    }

    return init;
}

static Obj *new_var_impl(VirtualMachine *vm, char *name, int name_len,
                         Token *tok, Type *ty) {
    Obj *var = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(var, 0, sizeof(Obj));
    var->name      = name;
    var->ty        = ty;
    var->align     = ty->align;
    var->tok             = tok;
    var->display_name    = tok ? arena_strndup(vm, tok->loc, tok->len) : name;
    var->is_maybe_unused = ty->is_maybe_unused;
    var->is_deprecated   = ty->is_deprecated;
    var->is_noreturn     = ty->is_noreturn;
    var->is_pure         = ty->is_pure;
    var->is_func_const   = ty->is_func_const;
    var->is_trusted      = ty->is_trusted;
    var->is_constructor  = ty->is_constructor;
    var->is_destructor   = ty->is_destructor;
    const TypeAttrs *ta  = type_attrs(ty);
    if (ta->asm_label || ta->deprecated_msg || ta->init_priority) {
        ObjAttr *attr        = obj_attr_mut(vm, var);
        attr->asm_label      = ta->asm_label;
        attr->deprecated_msg = ta->deprecated_msg;
        attr->init_priority  = ta->init_priority;
    }
    if (var->is_constructor || var->is_destructor) {
        // Reachable only via the attribute (gen() walks prog for
        // is_constructor/ is_destructor, not through any call site) — keep it
        // live under DCE.
        var->is_live = true;
        var->is_root = true;
    }
    // Checked C-style checked-pointer transport (#770/#482-484). The bounds
    // expression itself (if any) is
    // resolved later by resolve_checked_bounds() -- it reads the still-
    // unresolved token spans straight off var->ty->checked_bounds_arg1/arg2
    // rather than needing its own copy here.
    var->checked_kind                   = ty->checked_kind;
    if (type_chk(ty)->form)
        obj_chk_mut(vm, var)->checked_bounds_form = type_chk(ty)->form;
    push_scope(vm, name, name_len)->var = var;
    return var;
}

Obj *new_var(VirtualMachine *vm, char *name, int name_len, Type *ty) {
    return new_var_impl(vm, name, name_len, NULL, ty);
}

Obj *new_var_at(VirtualMachine *vm, Token *tok, Type *ty) {
    return new_var_impl(vm, get_ident(vm, tok), tok->len, tok, ty);
}

static Obj *new_lvar_impl(VirtualMachine *vm, char *name, int name_len,
                          Token *tok, Type *ty) {
    warn_if_shadowing(vm, tok);
    Obj *var             = new_var_impl(vm, name, name_len, tok, ty);
    var->is_local        = true;
    var->is_local_symbol = tok && name_len > 0;
    var->next            = vm->compiler.locals;
    vm->compiler.locals  = var;
    return var;
}

Obj *new_lvar(VirtualMachine *vm, char *name, int name_len, Type *ty) {
    return new_lvar_impl(vm, name, name_len, NULL, ty);
}

Obj *new_lvar_at(VirtualMachine *vm, Token *tok, Type *ty) {
    return new_lvar_impl(vm, get_ident(vm, tok), tok->len, tok, ty);
}

// A declarator's cleanup rides on its own Type copy (see
// apply_var_attrs_to_type); a leading one (`__attribute__((cleanup(f))) int a,
// b;`) stays on the declaration's attr and applies to every declarator.
// Clearing the Type keeps it from spreading to `__typeof__(v) t`.
void claim_cleanup(VirtualMachine *vm, Obj *var, VarAttr *attr) {
    Obj *fn = type_attrs(var->ty)->cleanup_fn;
    if (!fn && attr)
        fn = attr->cleanup_fn;
    if (!fn)
        return;
    if (type_attrs(var->ty)->cleanup_fn)
        type_attrs_mut(vm, var->ty)->cleanup_fn = NULL;
    obj_attr_mut(vm, var)->cleanup_fn     = fn;
    obj_attr_mut(vm, var)->cleanup_seq    = ++vm->compiler.cleanup_seq;
    fn->is_live         = true;
    fn->is_root         = true;
}

// Only automatic variables have a scope to clean up; gcc ignores the
// attribute everywhere else. A NULL tok drops it silently, as gcc does for an
// extern declaration.
void drop_cleanup_attr(VirtualMachine *vm, Type *ty, VarAttr *attr,
                       Token *tok) {
    if (!type_attrs(ty)->cleanup_fn && !(attr && attr->cleanup_fn))
        return;
    if (type_attrs(ty)->cleanup_fn)
        type_attrs_mut(vm, ty)->cleanup_fn = NULL;
    if (tok)
        warn_tok(vm, tok, CCCC_WARN_ATTRIBUTES, "'cleanup' attribute ignored");
}

void cleanup_on_type(VirtualMachine *vm, Token *tok) {
    warn_tok(vm, tok, CCCC_WARN_ATTRIBUTES,
             "'cleanup' attribute does not apply to types");
}

void link_gvar(VirtualMachine *vm, Obj *var) {
    var->next          = vm->compiler.globals;
    var->is_static     = true;
    var->is_definition = true;
    // #1250: every global built while compiling the comptime program (in
    // particular one spliced in on demand by comptime_index_splice's
    // CDK_OBJECT branch, src/macros.c) lands storage in the comptime
    // program's own data segment, not the runtime translation unit's -- see
    // is_macro_program_global's comment, src/cccc.h.
    var->is_macro_program_global = vm->compiler.in_macro_mode;
    vm->compiler.globals         = var;
}

static Obj *new_gvar_impl(VirtualMachine *vm, char *name, int name_len,
                          Token *tok, Type *ty) {
    drop_cleanup_attr(vm, ty, NULL, tok);
    Obj *var = new_var_impl(vm, name, name_len, tok, ty);
    link_gvar(vm, var);
    return var;
}

Obj *new_gvar(VirtualMachine *vm, char *name, int name_len, Type *ty) {
    return new_gvar_impl(vm, name, name_len, NULL, ty);
}

Obj *new_gvar_at(VirtualMachine *vm, Token *tok, Type *ty) {
    return new_gvar_impl(vm, get_ident(vm, tok), tok->len, tok, ty);
}

// Side-effect check for a checked-pointer bounds expression (#770/#483):
// bounds are re-evaluated at every checked access a checked pointer
// participates in (see the design note in docs/safety.md), so an expression
// with side effects would run once per access rather than once -- e.g.
// count(i++) would increment i on every dereference, not once. Recurses
// through every expression-level node kind reachable from assign()'s
// grammar (bounds expressions are parsed with assign(), never a full
// statement); flags assignment (compound assignment and ++/-- both lower to
// ND_ASSIGN, see to_assign()), function calls, and the atomic op kinds.
// Also recurses into ->then/->els (#949): ND_COND (the ternary `cond ? then
// : els`) stores its two branches there, separately from ->lhs/->rhs, so
// `c ? f() : g()` was missed entirely before this and reported
// side-effect-free even though evaluating it can call f() or g(). Every
// other child-bearing field reachable from this grammar (->body, ->init,
// ->inc, cas_*, atomic_expr) belongs to a node kind the switch above
// already returns true for, or to a statement kind only reachable via
// ND_STMT_EXPR, which also returns true -- so lhs/rhs/cond/then/els/args is
// the complete set.
bool node_has_side_effects(Node *n) {
    if (!n)
        return false;
    switch (n->kind) {
        case ND_ASSIGN:
        case ND_FUNCALL:
        case ND_BLOCK_CALL:
        case ND_MACRO_CALL: // not yet expanded; may run anything
        case ND_CAS:
        case ND_EXCH:
        case ND_ALOAD:
        case ND_ASTORE:
        case ND_FENCE:
        case ND_STMT_EXPR: // GNU statement expression; may contain anything
            return true;
        default:
            break;
    }
    if (node_has_side_effects(n->lhs) || node_has_side_effects(n->rhs) ||
        node_has_side_effects(node_ctl(n)->cond) ||
        node_has_side_effects(node_ctl(n)->then) ||
        node_has_side_effects(node_ctl(n)->els))
        return true;
    for (Node *a = n->args; a; a = a->next)
        if (node_has_side_effects(a))
            return true;
    return false;
}

// Shared classifier for "is this node a statement, not an expression" --
// used wherever a comptime macro's returned Node* has to be checked against
// the syntactic position it landed in (transform_node's ND_MACRO_CALL/
// ND_EXPR_STMT handling in macros.c, cc_quote_expand_lazy's want_stmt wrap in
// reflection.c). In statement position such a node splices in directly; in
// expression position it is a compile error, and it must never reach codegen
// as a bare expression (gen_expr has no arm for any of these kinds and would
// abort with an opaque "unsupported expression node kind N").
//
// Invariant: this set is exactly the node kinds gen_stmt() handles in
// src/codegen_stmt.c -- a kind that codegen treats as a statement is one
// this classifier must recognise. Keep the two in sync: adding a statement
// kind to gen_stmt() means adding it here too.
//
// Not included, on purpose: ND_LABEL_VAL (`&&label`), which sits right next
// to ND_LABEL in the NodeKind enum but is an *expression* producing a label
// address.
bool node_is_stmt_kind(Node *n) {
    if (!n)
        return false;
    switch (n->kind) {
        case ND_RETURN:
        case ND_IF:
        case ND_FOR:
        case ND_DO:
        case ND_SWITCH:
        case ND_CASE:
        case ND_BLOCK:
        case ND_GOTO:
        case ND_GOTO_EXPR:
        case ND_LABEL:
        case ND_EXPR_STMT:
        case ND_ASM:
            return true;
        default:
            return false;
    }
}

// The element count of a checked VLA dimension: its length snapshot, less the
// terminator slot of an `_Nt_checked` row. Typed, and fresh on every call.
Node *checked_vla_extent(VirtualMachine *vm, Type *ty, Token *tok) {
    Node *n = type_arr(ty)->vla_len;
    add_type(vm, n);
    if (ty->checked_kind == CHECKED_NTARRAY) {
        n = new_binary(vm, ND_SUB, n, new_long(vm, 1, tok), tok);
        add_type(vm, n);
    }
    return n;
}

// Resolves a checked pointer's bounds expression(s) from the raw token
// span(s) captured at attribute-parse time (Type.checked_bounds_arg1/arg2 --
// see its comment for why resolution is deferred) into real Node* ASTs, once
// `var` sits in a scope where anything its bounds reference is visible.
// Call sites: for parameters, once after create_param_lvars() finishes ALL
// params of the function (a bound may reference a LATER parameter, e.g.
// `count(n)` before `int n`); for locals/globals, immediately after
// new_lvar()/new_gvar() (anything a bound references must already be
// declared, same as ordinary C). Never called at all for a prototype-only
// declaration -- function() returns before opening a body scope, and a
// prototype has no accesses to check -- so its bounds token span is left
// permanently unresolved, which is correct, not an error (see #488 for the
// caller-side checking that would eventually consume it).
//
// checked_bounds_lo/checked_bounds_hi's stored meaning depends on the form:
//   CB_COUNT/CB_BYTE_COUNT: hi = resolved element/byte count `n`; lo is left
//                            NULL -- the base address is the checked
//                            pointer's own live value at each checked
//                            access, recomputed fresh by codegen (#484's
//                            per-access re-evaluation), not fixed here.
//   CB_RANGE:                lo/hi = resolved absolute bound expressions.
//   CB_UNKNOWN/CB_NONE:      neither set; no runtime check is ever emitted
//                            (CB_UNKNOWN is the bounds(unknown) escape
//                            hatch: the checked type is recorded, but
//                            trusted rather than enforced).
//
// Shared by resolve_checked_bounds() (Obj: locals/params/globals) and
// resolve_member_checked_bounds() (#921: struct/union members) -- the only
// difference between the two callers is *which scope* is active when this
// runs (a real variable scope vs. the synthetic placeholder scope
// resolve_member_checked_bounds() sets up), which is entirely the caller's
// concern; this function just re-parses token spans with assign() in
// whatever scope happens to be current. `form`/`arg1`/`arg2` are read
// straight off `ty` rather than requiring an Obj, so a member can call this
// with `mem->ty` directly. Returns immediately (leaving *out_lo/*out_hi
// untouched) for CB_NONE/CB_UNKNOWN -- callers are expected to have already
// skipped those forms via their own cheaper check, this is just a second
// line of defense.
static void resolve_bounds_tokens(VirtualMachine *vm, Type *ty, Token *name,
                                  Node **out_lo, Node **out_hi) {
    if (type_chk(ty)->form == CB_NONE || type_chk(ty)->form == CB_UNKNOWN)
        return;

    // #487: a checked ARRAY's (or checked-array-adjusted parameter's) bounds
    // form is CB_COUNT same as a checked pointer's count(n), but the count is
    // the array's own compile-time extent, not a deferred token span to
    // re-parse -- checked_bounds_arg1 is left NULL by declarator()/
    // func_params() for this case, and checked_array_extent carries the
    // already-resolved element count instead (see its comment in src/cccc.h).
    // No side-effect check is needed: a plain integer literal can't have one.
    if (!type_chk(ty)->arg1 && type_chk(ty)->checked_array_extent > 0) {
        *out_hi = new_long(vm, type_chk(ty)->checked_array_extent, name);
        return;
    }

    // A local checked VLA is bounded by its declaration's one-time length
    // snapshot (compute_vla_size()), not by re-reading the extent expression.
    // A VLA parameter has checked_bounds_arg1 and takes the path below.
    if (ty->kind == TY_VLA && !type_chk(ty)->arg1 &&
        type_chk(ty)->vla_extent_tok) {
        *out_hi = checked_vla_extent(vm, ty, name);
        return;
    }

    // An incomplete checked array (`int a _Checked[] = {...}`) has no extent
    // until its initializer sizes it; the initializer path resolves again.
    if (!type_chk(ty)->arg1 && type_chk(ty)->form == CB_COUNT)
        return;

    Token *tok;

    if (type_chk(ty)->form == CB_RANGE) {
        tok      = type_chk(ty)->arg1;
        Node *lo = assign(vm, &tok, tok);
        add_type(vm, lo);
        if (node_has_side_effects(lo))
            error_tok(vm, type_chk(ty)->arg1,
                      "checked-pointer bounds expression must not have side "
                      "effects -- it is re-evaluated at every access");

        tok      = type_chk(ty)->arg2;
        Node *hi = assign(vm, &tok, tok);
        add_type(vm, hi);
        if (node_has_side_effects(hi))
            error_tok(vm, type_chk(ty)->arg2,
                      "checked-pointer bounds expression must not have side "
                      "effects -- it is re-evaluated at every access");

        *out_lo = lo;
        *out_hi = hi;
        return;
    }

    // CB_COUNT / CB_BYTE_COUNT
    tok     = type_chk(ty)->arg1;
    Node *n = assign(vm, &tok, tok);
    add_type(vm, n);
    if (node_has_side_effects(n))
        error_tok(vm, type_chk(ty)->arg1,
                  "checked-pointer bounds expression must not have side "
                  "effects -- it is re-evaluated at every access");
    // `_Nt_checked[n]` reserves the last slot for the terminator.
    if (type_chk(ty)->vla_extent_tok && ty->checked_kind == CHECKED_NTARRAY) {
        n = new_binary(vm, ND_SUB, n, new_long(vm, 1, tok), tok);
        add_type(vm, n);
    }
    *out_hi = n;
}

void resolve_checked_bounds(VirtualMachine *vm, Obj *var) {
    resolve_bounds_tokens(vm, var->ty, var->tok,
                          &obj_chk_mut(vm, var)->checked_bounds_lo,
                          &obj_chk_mut(vm, var)->checked_bounds_hi);
}

// Walks a resolved member-bounds template (see Member.checked_bounds_lo/hi's
// comment) validating every ND_VAR it contains. Called once per member
// bounds expression, right after resolve_bounds_tokens() -- separate from
// that function because this check is member-bounds-specific (an ordinary
// Obj-rooted bounds expression can reference any in-scope local/param/
// global, so this validation would be wrong there). A sibling field
// reference resolves to a checked_self_member placeholder (legal); a global
// resolves to a non-local Obj (legal, same as today's Obj-rooted bounds); a
// LOCAL leaking in from whatever scope struct_members() happens to be
// nested in (e.g. a local struct definition) is rejected -- the struct type
// can outlive that local, so trusting it would be unsound. A bit-field
// sibling is rejected outright rather than supported: nothing downstream
// (compute_checked_bounds's ND_MEMBER substitution) extracts a bit-field's
// value, and doing so would need to duplicate the bit-extraction codegen
// path for no real benefit -- v1 chooses to reject, not to add that.
static void check_member_bounds_template(VirtualMachine *vm, Node *n,
                                         Token *tok) {
    if (!n)
        return;
    if (n->kind == ND_VAR) {
        Obj *v = n->var;
        if (obj_chk(v)->checked_self_member) {
            if (obj_chk(v)->checked_self_member->is_bitfield)
                error_tok(
                    vm, tok,
                    "a checked-pointer bounds expression cannot reference "
                    "a bit-field member");
        } else if (v->is_local) {
            error_tok(vm, tok,
                      "checked-pointer bounds on a struct member may only "
                      "reference sibling members or globals");
        }
    }
    check_member_bounds_template(vm, n->lhs, tok);
    check_member_bounds_template(vm, n->rhs, tok);
    check_member_bounds_template(vm, node_ctl(n)->cond, tok);
    check_member_bounds_template(vm, node_ctl(n)->then, tok);
    check_member_bounds_template(vm, node_ctl(n)->els, tok);
}

// Resolves checked-pointer bounds expressions on struct/union members
// (#770/#483/#921) once the full member list of a struct/union is known --
// a bound may name a LATER sibling field, e.g. `count(n)` on a member that
// textually precedes `int n`, the same reason parameter bounds are resolved
// only after create_param_lvars() finishes all params (see
// resolve_checked_bounds()'s call site for parameters). Builds a synthetic
// scope populated with one throwaway placeholder Obj per named member (see
// Obj.checked_self_member's comment) so resolve_bounds_tokens()'s ordinary
// assign()-based re-parse resolves sibling-field identifiers to those
// placeholders instead of erroring "undeclared identifier" -- struct scope
// isn't a variable scope, so this manufactures one just for the resolve.
void resolve_member_checked_bounds(VirtualMachine *vm, Member *members) {
    bool any = false;
    for (Member *mem = members; mem; mem = mem->next)
        if (mem->name && type_chk(mem->ty)->form != CB_NONE &&
            type_chk(mem->ty)->form != CB_UNKNOWN) {
            any = true;
            break;
        }
    if (!any)
        return;

    enter_scope(vm);
    for (Member *mem = members; mem; mem = mem->next) {
        if (!mem->name)
            continue;
        Obj *placeholder = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
        memset(placeholder, 0, sizeof(Obj));
        placeholder->name = arena_strndup(vm, mem->name->loc, mem->name->len);
        placeholder->display_name                           = placeholder->name;
        placeholder->ty                                     = mem->ty;
        obj_chk_mut(vm, placeholder)->checked_self_member                    = mem;
        push_scope(vm, mem->name->loc, mem->name->len)->var = placeholder;
    }
    for (Member *mem = members; mem; mem = mem->next) {
        if (!mem->name || type_chk(mem->ty)->form == CB_NONE ||
            type_chk(mem->ty)->form == CB_UNKNOWN)
            continue;
        resolve_bounds_tokens(vm, mem->ty, mem->name, &mem->checked_bounds_lo,
                              &mem->checked_bounds_hi);
        check_member_bounds_template(vm, mem->checked_bounds_lo, mem->name);
        check_member_bounds_template(vm, mem->checked_bounds_hi, mem->name);
    }
    leave_scope(vm);
}

// Walks a resolved parameter-bounds template (Type.checked_param_bounds_lo/hi,
// #488) validating every ND_VAR it contains -- the parameter analogue of
// check_member_bounds_template() above. A sibling-parameter reference
// resolves to a checked_self_param_idx placeholder (legal, substituted with
// the actual argument expression at each call site by
// clone_param_bounds_node(), src/parse_checked.c); a global resolves to a
// non-local Obj (legal); a LOCAL leaking in from whatever scope the function
// declarator happens to be nested in would be unsound to trust the same way
// a struct member's leaked local is -- resolve_param_checked_bounds() below
// pins resolution to file scope specifically so this case can never actually
// occur, but the check stays as defense in depth (e.g. if that pin is ever
// weakened).
static void check_param_bounds_template(VirtualMachine *vm, Node *n,
                                        Token *tok) {
    if (!n)
        return;
    if (n->kind == ND_VAR) {
        Obj *v = n->var;
        if (!obj_chk(v)->checked_self_param_idx && v->is_local)
            error_tok(vm, tok,
                      "checked-pointer bounds on a function parameter may "
                      "only reference sibling parameters or globals");
    }
    check_param_bounds_template(vm, n->lhs, tok);
    check_param_bounds_template(vm, n->rhs, tok);
    check_param_bounds_template(vm, node_ctl(n)->cond, tok);
    check_param_bounds_template(vm, node_ctl(n)->then, tok);
    check_param_bounds_template(vm, node_ctl(n)->els, tok);
}

// The scope file-scope names are declared in: the file's own scope, which sits
// under the scope its pre-parse calls declared into.
void walk_to_file_scope(VirtualMachine *vm) {
    Scope *file =
        vm->compiler.in_macro_mode ? NULL : vm->compiler.runtime_file_scope;
    while (vm->compiler.scope->next && vm->compiler.scope != file)
        vm->compiler.scope = vm->compiler.scope->next;
}

// #488: resolves a function type's checked-pointer PARAMETER bounds
// expressions into a reusable TEMPLATE, once per distinct function Type, for
// rewrite_checked_call_args() (src/parse_checked.c) to substitute at every
// call site. A prototype-only declaration never resolves its parameters'
// bounds tokens through resolve_checked_bounds() (it has no body scope to
// resolve into and no accesses of its own to check); this consumes those
// token spans instead. resolve_type_checked_bounds() calls it where the
// declaration is parsed, so a bad bound is diagnosed there; the call in
// rewrite_checked_call_args() only covers function types no declaration hook
// reached (a cast, a K&R definition's patched parameters).
//
// Mirrors resolve_member_checked_bounds() immediately above -- same
// synthetic-scope-of-placeholders shape -- with one deliberate difference:
// this scope is pinned to FILE scope before entering it (walking
// vm->compiler.scope up via ->next), not left at whatever scope happens to
// be current, so a bound naming a global binds to the globals declared before
// the function type, the same as every other bounds resolution in the
// compiler.
//
// Idempotent and cheap to over-call: checked_param_tmpl_done (on the
// TY_FUNC type itself, not on any one parameter) is set unconditionally
// before the scope-of-placeholders work below runs, so a function type
// with no enforceable parameter bounds at all still short-circuits on
// every call after the first. Guarded on !in_type_lookahead, same reason
// cc_check_checked_scope_decl() is: resolve_bounds_tokens() can call
// error_tok() and a speculative type-lookahead declarator probe must never
// fire a fatal error for a declaration that is about to be discarded.
void resolve_param_checked_bounds(VirtualMachine *vm, Type *fn_ty) {
    if (type_chk(fn_ty)->param_tmpl_done || vm->compiler.in_type_lookahead)
        return;
    type_chk_mut(vm, fn_ty)->param_tmpl_done = true;

    Type *ret                      = fn_ty->return_ty;
    bool  ret_has_bounds =
        ret && ret->kind == TY_PTR && ret->checked_kind != CHECKED_NONE &&
        type_chk(ret)->form != CB_NONE && type_chk(ret)->form != CB_UNKNOWN;
    bool  any                      = ret_has_bounds;
    for (Type *p = fn_ty->params; p && !any; p = p->next)
        if (type_chk(p)->form != CB_NONE && type_chk(p)->form != CB_UNKNOWN)
            any = true;
    if (!any)
        return;

    Scope *saved_scope = vm->compiler.scope;
    walk_to_file_scope(vm);
    enter_scope(vm);

    int idx = 0;
    for (Type *p = fn_ty->params; p; p = p->next) {
        idx++;
        if (!p->param_name)
            continue;
        Obj *placeholder = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
        memset(placeholder, 0, sizeof(Obj));
        placeholder->name =
            arena_strndup(vm, p->param_name->loc, p->param_name->len);
        placeholder->display_name                       = placeholder->name;
        placeholder->ty                                 = p;
        obj_chk_mut(vm, placeholder)->checked_self_param_idx             = idx;
        push_scope(vm, p->param_name->loc, p->param_name->len)->var =
            placeholder;
    }

    for (Type *p = fn_ty->params; p; p = p->next) {
        if (type_chk(p)->form == CB_NONE || type_chk(p)->form == CB_UNKNOWN)
            continue;
        Token *err_tok = p->param_name ? p->param_name : type_chk(p)->arg1;
        resolve_bounds_tokens(vm, p, p->param_name,
                              &type_chk_mut(vm, p)->param_bounds_lo,
                              &type_chk_mut(vm, p)->param_bounds_hi);
        check_param_bounds_template(vm, type_chk(p)->param_bounds_lo, err_tok);
        check_param_bounds_template(vm, type_chk(p)->param_bounds_hi, err_tok);
    }

    if (ret_has_bounds) {
        Token *err_tok = type_chk(ret)->arg1;
        resolve_bounds_tokens(vm, ret, NULL,
                              &type_chk_mut(vm, fn_ty)->ret_bounds_lo,
                              &type_chk_mut(vm, fn_ty)->ret_bounds_hi);
        check_param_bounds_template(vm, type_chk(fn_ty)->ret_bounds_lo,
                                    err_tok);
        check_param_bounds_template(vm, type_chk(fn_ty)->ret_bounds_hi,
                                    err_tok);
    }

    leave_scope(vm);
    vm->compiler.scope = saved_scope;
}

// Resolves the parameter bounds templates of every function type reachable
// from `ty` through pointers, arrays and function parameters/returns, so a bad
// bound is diagnosed at the declaration that spells it. Struct members are
// resolved at their own declaration.
void resolve_type_checked_bounds(VirtualMachine *vm, Type *ty) {
    while (ty &&
           (ty->kind == TY_PTR || ty->kind == TY_ARRAY || ty->kind == TY_VLA))
        ty = ty->base;
    if (!ty || ty->kind != TY_FUNC)
        return;
    resolve_param_checked_bounds(vm, ty);
    for (Type *p = ty->params; p; p = p->next)
        resolve_type_checked_bounds(vm, p);
    resolve_type_checked_bounds(vm, ty->return_ty);
}

// Structural equality of two resolved bounds templates. A sibling parameter
// is a placeholder Obj, so it compares by position, not by spelling.
static bool checked_tmpl_equal(Node *a, Node *b) {
    if (a == b)
        return true;
    if (!a || !b || a->kind != b->kind)
        return false;
    switch (a->kind) {
        case ND_NUM:
            return a->val == b->val && node_lit(a)->fval == node_lit(b)->fval;
        case ND_VAR:
            if (obj_chk(a->var)->checked_self_param_idx ||
                obj_chk(b->var)->checked_self_param_idx)
                return obj_chk(a->var)->checked_self_param_idx ==
                       obj_chk(b->var)->checked_self_param_idx;
            return a->var == b->var;
        case ND_MEMBER:
            if (a->member != b->member)
                return false;
            break;
        case ND_CAST:
            if (!a->ty || !b->ty || !is_compatible(a->ty, b->ty))
                return false;
            break;
        case ND_FUNCALL: {
            Node *x = a->args, *y = b->args;
            for (; x && y; x = x->next, y = y->next)
                if (!checked_tmpl_equal(x, y))
                    return false;
            if (x || y)
                return false;
            break;
        }
        case ND_BLOCK:
        case ND_STMT_EXPR:
        case ND_ASM:
            return false;
        default:
            break;
    }
    return checked_tmpl_equal(a->lhs, b->lhs) &&
           checked_tmpl_equal(a->rhs, b->rhs) &&
           checked_tmpl_equal(node_ctl(a)->cond, node_ctl(b)->cond) &&
           checked_tmpl_equal(node_ctl(a)->then, node_ctl(b)->then) &&
           checked_tmpl_equal(node_ctl(a)->els, node_ctl(b)->els);
}

static bool checked_bounds_conflict(Type *o, Node *o_lo, Node *o_hi, Type *n,
                                    Node *n_lo, Node *n_hi) {
    if (o->checked_kind != CHECKED_NONE && n->checked_kind != CHECKED_NONE &&
        o->checked_kind != n->checked_kind)
        return true;
    if (type_chk(o)->form == CB_NONE || type_chk(n)->form == CB_NONE)
        return false;
    return type_chk(o)->form != type_chk(n)->form ||
           type_chk(o)->checked_array_extent !=
               type_chk(n)->checked_array_extent ||
           !checked_tmpl_equal(o_lo, n_lo) || !checked_tmpl_equal(o_hi, n_hi);
}

static void checked_conflict_error(VirtualMachine *vm, Type *n, Token *new_tok,
                                   Token *old_tok, const char *name,
                                   const char *what) {
    Token *at = n->param_name ? n->param_name : type_chk(n)->arg1;
    if (!at)
        at = new_tok;
    error_tok(vm, at,
              "conflicting checked-pointer bounds for %s of '%s' (first "
              "declared at %s:%d)",
              what, name,
              old_tok->filename ? old_tok->filename : old_tok->file->name,
              old_tok->line_no);
}

// Errors when the two function types spell different bounds for the same
// parameter or return value. Recurses into function-pointer parameters.
static void check_checked_iface_conflict(VirtualMachine *vm, Type *old_ty,
                                         Type *ty, const char *name,
                                         Token *old_tok, Token *new_tok) {
    resolve_param_checked_bounds(vm, old_ty);
    resolve_param_checked_bounds(vm, ty);

    Type *o = old_ty->return_ty, *n = ty->return_ty;
    if (o && n && o->kind == TY_PTR && n->kind == TY_PTR &&
        checked_bounds_conflict(
            o, type_chk(old_ty)->ret_bounds_lo, type_chk(old_ty)->ret_bounds_hi,
            n, type_chk(ty)->ret_bounds_lo, type_chk(ty)->ret_bounds_hi))
        checked_conflict_error(vm, n, new_tok, old_tok, name,
                               "the return value");

    int idx = 0;
    for (o = old_ty->params, n = ty->params; o && n; o = o->next, n = n->next) {
        idx++;
        if (checked_bounds_conflict(o, type_chk(o)->param_bounds_lo,
                                    type_chk(o)->param_bounds_hi, n,
                                    type_chk(n)->param_bounds_lo,
                                    type_chk(n)->param_bounds_hi)) {
            char what[32];
            snprintf(what, sizeof what, "parameter %d", idx);
            checked_conflict_error(vm, n, new_tok, old_tok, name, what);
        }
        if (o->kind == TY_PTR && n->kind == TY_PTR && o->base && n->base &&
            o->base->kind == TY_FUNC && n->base->kind == TY_FUNC)
            check_checked_iface_conflict(vm, o->base, n->base, name, old_tok,
                                         new_tok);
    }
}

static bool checked_needs_adopt(Type *o, Type *n, bool defaults) {
    if (defaults)
        return o->kind == TY_PTR && o->checked_kind == CHECKED_NONE &&
               type_chk(o)->form == CB_NONE && type_chk(n)->form != CB_NONE;
    return (o->checked_kind == CHECKED_NONE &&
            n->checked_kind != CHECKED_NONE) ||
           (type_chk(o)->form == CB_NONE && type_chk(n)->form != CB_NONE);
}

static void checked_adopt(VirtualMachine *vm, Type *dst, Type *src) {
    if (dst->checked_kind == CHECKED_NONE)
        dst->checked_kind = src->checked_kind;
    if (type_chk(dst)->form != CB_NONE || type_chk(src)->form == CB_NONE)
        return;
    TypeChecked       *d    = type_chk_mut(vm, dst);
    const TypeChecked *c    = type_chk(src);
    d->form                 = c->form;
    d->arg1                 = c->arg1;
    d->arg2                 = c->arg2;
    d->checked_array_extent = c->checked_array_extent;
    d->vla_extent_tok       = c->vla_extent_tok;
    d->param_bounds_lo      = c->param_bounds_lo;
    d->param_bounds_hi      = c->param_bounds_hi;
}

// `defaults` merges a built-in table prototype (apply_checked_libc_bounds):
// it only fills pointer parameters that spell neither a kind nor bounds, and
// never reports a conflict, so a user's own annotation always wins.
static void merge_checked_interface_impl(VirtualMachine *vm, Obj *fn, Type *ty,
                                         Token *new_tok, bool defaults) {
    Type *old_ty = fn->ty;
    if (!old_ty || old_ty == ty || old_ty->kind != TY_FUNC ||
        ty->kind != TY_FUNC || vm->compiler.in_type_lookahead)
        return;
    int n_old = 0, n_new = 0;
    for (Type *p = old_ty->params; p; p = p->next)
        n_old++;
    for (Type *p = ty->params; p; p = p->next)
        n_new++;
    if (n_old != n_new || !n_old)
        return;

    if (!defaults && obj_chk(fn)->checked_libc_mask) {
        // Bounds the libc table supplied give way to the ones spelled here.
        Type *reset = copy_type(vm, old_ty);
        Type **tail = &reset->params;
        int     idx = 0;
        for (Type *o = old_ty->params, *n = ty->params; o && n;
             o = o->next, n = n->next, idx++) {
            Type *c = copy_type(vm, o);
            if ((obj_chk(fn)->checked_libc_mask & (1u << idx)) &&
                type_chk(n)->form != CB_NONE) {
                c->checked_kind              = CHECKED_NONE;
                type_chk_mut(vm, c)->form             = CB_NONE;
                type_chk_mut(vm, c)->arg1             = NULL;
                type_chk_mut(vm, c)->arg2             = NULL;
                type_chk_mut(vm, c)->param_bounds_lo  = NULL;
                type_chk_mut(vm, c)->param_bounds_hi  = NULL;
                obj_chk_mut(vm, fn)->checked_libc_mask       &= ~(1u << idx);
            }
            *tail = c;
            tail  = &c->next;
        }
        *tail          = NULL;
        type_chk_mut(vm, reset)->param_tmpl_done = true;
        fn->ty         = old_ty = reset;
    }

    if (defaults) {
        resolve_param_checked_bounds(vm, old_ty);
        resolve_param_checked_bounds(vm, ty);
    } else
        check_checked_iface_conflict(vm, old_ty, ty, fn->name,
                                     fn->tok ? fn->tok : new_tok, new_tok);

    bool ret_adopt = !defaults && old_ty->return_ty && ty->return_ty &&
                     old_ty->return_ty->kind == TY_PTR &&
                     ty->return_ty->kind == TY_PTR &&
                     checked_needs_adopt(old_ty->return_ty, ty->return_ty,
                                         false);
    bool adopt     = ret_adopt;
    for (Type *o = old_ty->params, *n = ty->params; o && !adopt;
         o = o->next, n = n->next)
        adopt = checked_needs_adopt(o, n, defaults);
    if (!adopt)
        return;

    Type *merged = copy_type(vm, old_ty);
    if (ret_adopt) {
        merged->return_ty = copy_type(vm, old_ty->return_ty);
        checked_adopt(vm, merged->return_ty, ty->return_ty);
        if (type_chk(old_ty->return_ty)->form == CB_NONE) {
            type_chk_mut(vm, merged)->ret_bounds_lo =
                type_chk(ty)->ret_bounds_lo;
            type_chk_mut(vm, merged)->ret_bounds_hi =
                type_chk(ty)->ret_bounds_hi;
        }
    }
    Type **tail = &merged->params;
    for (Type *o = old_ty->params, *n = ty->params; o;
         o = o->next, n = n->next) {
        Type *c = copy_type(vm, o);
        if (!defaults || checked_needs_adopt(o, n, true))
            checked_adopt(vm, c, n);
        *tail = c;
        tail  = &c->next;
    }
    *tail  = NULL;
    fn->ty = merged;
}

// A redeclaration of `fn` as `ty`: errors on bounds that disagree, and gives
// fn->ty any bounds only the new declaration spells, so later calls are checked
// against them. fn->ty is copied first because a typedef may share it.
// Adoption is top-level only: callers never see a callback parameter's own
// bounds, so adopting them into fn->ty would change nothing.
void merge_checked_interface(VirtualMachine *vm, Obj *fn, Type *ty,
                             Token *new_tok) {
    merge_checked_interface_impl(vm, fn, ty, new_tok, false);
}

void merge_checked_interface_defaults(VirtualMachine *vm, Obj *fn, Type *ty) {
    merge_checked_interface_impl(vm, fn, ty, NULL, true);
}

// A copy of `def_fn` carrying the bounds only `proto_fn` spells, or NULL when
// there is nothing to adopt. The copy keeps the prototype's resolved
// templates, so none is re-parsed against the definition's parameter names.
static Type *adopt_fn_iface(VirtualMachine *vm, Type *def_fn, Type *proto_fn) {
    if (def_fn->kind != TY_FUNC || proto_fn->kind != TY_FUNC)
        return NULL;
    resolve_param_checked_bounds(vm, def_fn);
    resolve_param_checked_bounds(vm, proto_fn);

    Type *merged  = copy_type(vm, def_fn);
    bool  changed = false;
    Type  head    = {0};
    Type *tail    = &head;
    Type *p       = proto_fn->params;
    for (Type *d = def_fn->params, *next; d; d = next) {
        next = d->next;
        if (!p)
            return NULL;
        Type *c = d;
        if (d->kind == TY_PTR && p->kind == TY_PTR) {
            if (checked_needs_adopt(d, p, false)) {
                c = copy_type(vm, d);
                checked_adopt(vm, c, p);
                changed = true;
            }
            if (d->base && p->base) {
                Type *nested = adopt_fn_iface(vm, d->base, p->base);
                if (nested) {
                    if (c == d)
                        c = copy_type(vm, d);
                    c->base = nested;
                    changed = true;
                }
            }
        }
        tail->next = c;
        tail       = c;
        p          = p->next;
    }
    if (p)
        return NULL;
    tail->next     = NULL;
    merged->params = head.next;

    Type *dr = def_fn->return_ty, *pr = proto_fn->return_ty;
    if (dr && pr && dr->kind == TY_PTR && pr->kind == TY_PTR &&
        checked_needs_adopt(dr, pr, false)) {
        merged->return_ty = copy_type(vm, dr);
        checked_adopt(vm, merged->return_ty, pr);
        if (type_chk(dr)->form == CB_NONE) {
            type_chk_mut(vm, merged)->ret_bounds_lo =
                type_chk(proto_fn)->ret_bounds_lo;
            type_chk_mut(vm, merged)->ret_bounds_hi =
                type_chk(proto_fn)->ret_bounds_hi;
        }
        changed = true;
    }
    if (!changed)
        return NULL;
    type_chk_mut(vm, merged)->param_tmpl_done = true;
    return merged;
}

// Gives the definition's own parameter types the bounds a prior declaration
// spells and the definition does not, so the body is checked against them.
// Bounds the libc table supplied are left out: they describe callers, not a
// user's own implementation. Returns a mask of the parameters that took
// top-level bounds; function-pointer parameters are adopted in place.
unsigned adopt_checked_definition_bounds(VirtualMachine *vm, Obj *fn,
                                         Type *def_ty) {
    Type *proto = fn->ty;
    if (!(vm->flags & CCCC_CHECKED_BOUNDS) || !proto || proto == def_ty ||
        proto->kind != TY_FUNC || def_ty->kind != TY_FUNC ||
        vm->compiler.in_type_lookahead)
        return 0;
    resolve_param_checked_bounds(vm, proto);
    resolve_param_checked_bounds(vm, def_ty);

    unsigned mask = 0;
    Type     head = {0};
    Type    *tail = &head;
    Type    *p    = proto->params;
    int      idx  = 0;
    for (Type *d = def_ty->params, *next; d; d = next, idx++) {
        next = d->next;
        if (!p)
            return 0;
        Type *c = d;
        if (idx < 32 && !(obj_chk(fn)->checked_libc_mask & (1u << idx)) &&
            d->kind == TY_PTR && p->kind == TY_PTR) {
            if (checked_needs_adopt(d, p, false)) {
                c = copy_type(vm, d);
                checked_adopt(vm, c, p);
                mask |= 1u << idx;
            }
            if (d->base && p->base) {
                Type *nested = adopt_fn_iface(vm, d->base, p->base);
                if (nested) {
                    if (c == d)
                        c = copy_type(vm, d);
                    c->base = nested;
                }
            }
        }
        tail->next = c;
        tail       = c;
        p          = p->next;
    }
    if (p)
        return 0;
    tail->next     = NULL;
    def_ty->params = head.next;
    return mask;
}

// Create a function Obj that is NOT in the global scope or globals list.
// Used for __builtin_strlen/__builtin_strcmp stubs so they don't interfere
// with user redeclarations of strlen/strcmp.
Obj *new_private_func_obj(VirtualMachine *vm, const char *name, Type *ty) {
    Obj *var = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(var, 0, sizeof(Obj));
    var->name          = (char *)name;
    var->display_name  = (char *)name;
    var->ty            = ty;
    var->is_function   = true;
    var->is_definition = false;
    return var;
}

Obj *new_implicit_function(VirtualMachine *vm, Token *tok) {
    Type *ty           = func_type(vm, ty_int);
    ty->is_variadic    = true;
    ty->is_unprototyped = true;

    Scope *saved_scope = vm->compiler.scope;
    walk_to_file_scope(vm);
    Obj *fn = new_gvar(vm, arena_strndup(vm, tok->loc, tok->len), tok->len, ty);
    vm->compiler.scope = saved_scope;

    fn->is_function    = true;
    fn->is_definition  = false;
    fn->is_static      = false;
    fn->is_implicit    = true;
    return fn;
}

char *new_unique_name(VirtualMachine *vm) {
    return arena_format(vm, ".L..%d", vm->compiler.unique_name_counter++);
}

Obj *new_anon_gvar(VirtualMachine *vm, Type *ty) {
    char *name = new_unique_name(vm);
    return new_gvar(vm, name, strlen(name), ty);
}

Obj *new_string_literal(VirtualMachine *vm, char *p, Type *ty) {
    Obj *var               = new_anon_gvar(vm, ty);
    var->init_data         = p;
    var->is_string_literal = true;
    return var;
}

char *get_ident(VirtualMachine *vm, Token *tok) {
    if (tok->kind != TK_IDENT)
        error_tok(vm, tok, "expected an identifier, found '%.*s'", tok->len,
                  tok->loc);
    char *s = arena_alloc(&vm->compiler.parser_arena, tok->len + 1);
    memcpy(s, tok->loc, tok->len);
    s[tok->len] = '\0';
    return s;
}

// Error recovery helper: Skip to end of statement (semicolon or closing brace)
Token *skip_to_stmt_end(VirtualMachine *vm, Token *tok) {
    int paren_depth = 0, brace_depth = 0;

    while (tok->kind != TK_EOF) {
        if (equal(tok, "("))
            paren_depth++;
        if (equal(tok, ")") && paren_depth > 0)
            paren_depth--;
        if (equal(tok, "{"))
            brace_depth++;
        if (equal(tok, "}")) {
            if (brace_depth > 0) {
                brace_depth--;
            } else {
                return tok; // Found unmatched closing brace
            }
        }

        // Only treat semicolon as end if we're at same nesting level
        if (paren_depth == 0 && brace_depth == 0 && equal(tok, ";"))
            return tok->next;

        tok = tok->next;
    }
    return tok;
}

// Error recovery helper: Skip to next declarator boundary
Token *skip_to_decl_boundary(VirtualMachine *vm, Token *tok) {
    int paren_depth = 0;

    while (tok->kind != TK_EOF) {
        if (equal(tok, "("))
            paren_depth++;
        if (equal(tok, ")") && paren_depth > 0)
            paren_depth--;

        if (paren_depth == 0) {
            if (equal(tok, ","))
                return tok->next; // Next declarator
            if (equal(tok, ";"))
                return tok->next; // End of declaration
            if (equal(tok, "{"))
                return tok;       // Function body start
        }

        tok = tok->next;
    }
    return tok;
}

Type *find_typedef(VirtualMachine *vm, Token *tok) {
    if (tok->kind == TK_IDENT) {
        VarScope *sc = find_var(vm, tok);
        if (sc)
            return sc->type_def;
    }
    return NULL;
}

void push_tag_scope(VirtualMachine *vm, Token *tok, Type *ty) {
    TagScopeNode *node =
        arena_alloc(&vm->compiler.parser_arena, sizeof(TagScopeNode));
    node->name               = tok->loc;
    node->name_len           = tok->len;
    node->ty                 = ty;
    node->next               = vm->compiler.scope->tags;
    vm->compiler.scope->tags = node;
    hashmap_put2_borrowed(&vm->compiler.scope->tag_map, tok->loc, tok->len,
                          node);
    record_type_name(vm, ty, tok->loc, tok->len, true, tok);
}
