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
    for (TestFnRecord *r = vm->compiler.test.test_fns; r; r = r->next)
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
    for (TestFnRecord *r = vm->compiler.test.test_fns; r; r = r->next) {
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

// Nothing passes an argument to a test or a hook. `file` tells apart static
// functions of one name.
void check_test_params(VirtualMachine *vm, const char *name, Type *ty,
                       File *file, Token *tok) {
    if (!ty || ty->is_unprototyped || (!ty->params && !ty->is_variadic))
        return;
    const char *what = NULL;
    for (TestFnRecord *r = vm->compiler.test.test_fns; r && !what; r = r->next)
        if (r->file == file && !strcmp(r->name, name))
            what = "test";
    for (TestSetupRecord *r = vm->compiler.test.test_setups; r && !what;
         r                  = r->next)
        if (r->file == file && !strcmp(r->fn_name, name))
            what = "test hook";
    if (what)
        error_tok(vm,
                  ty->params && ty->params->param_name ? ty->params->param_name
                                                       : tok,
                  "a %s takes no parameters", what);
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
}

// Comptime passes look names up in a finished input's file scope, so its maps
// stay.
void cc_leave_top_file_scope(VirtualMachine *vm) {
    if (!vm->compiler.scope)
        return;
    warn_unused_scope(vm, vm->compiler.scope);
    vm->compiler.scope = vm->compiler.scope->next;
}

static void check_nested_fns_defined(VirtualMachine *vm, Scope *sc) {
    for (VarScopeNode *node = sc->vars; node; node = node->next)
        if (node->var && node->var->is_nested && !node->var->is_block &&
            !node->var->is_definition)
            error_tok(vm, node->var->tok,
                      "nested function '%s' declared but never defined",
                      obj_display_name(node->var));
}

void leave_scope(VirtualMachine *vm) {
    check_nested_fns_defined(vm, vm->compiler.scope);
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
        vs           = scope_find_var(sc, tok->loc, tok->len);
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
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next) {
        if (pm->is_macro_entry && strlen(pm->name) == tok->len &&
            strncmp(pm->name, tok->loc, tok->len) == 0) {
            return pm;
        }
    }
    return NULL;
}

MacroFn *find_attribute_macro(VirtualMachine *vm, Token *ns, Token *name) {
    return vm->compiler.comptime.in_macro_mode
               ? NULL
               : declared_attribute_macro(vm, ns, name);
}

MacroFn *declared_attribute_macro(VirtualMachine *vm, Token *ns, Token *name) {
    if (!ns)
        return NULL;
    if (name->kind != TK_IDENT && name->kind != TK_KEYWORD)
        return NULL;
    bool cccc = equal(ns, "cccc");
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next) {
        for (int i = 0; i < pm->attribute_names.len; i++) {
            const char *key = pm->attribute_names.data[i];
            if (!cccc) {
                if (strncmp(key, ns->loc, ns->len) ||
                    strncmp(key + ns->len, "::", 2))
                    continue;
                key += ns->len + 2;
            }
            if (strlen(key) == name->len &&
                !strncmp(key, name->loc, name->len))
                return pm;
        }
    }
    return NULL;
}

bool attr_handler_has(const MacroFn *handler, const char *option) {
    for (int i = 0; i < handler->attribute_names.len; i++) {
        const char *key = handler->attribute_names.data[i];
        if (!strncmp(key, "opt ", 4) && !strcmp(key + 4, option))
            return true;
    }
    return false;
}

CustomAttrUse *append_custom_attr(VirtualMachine *vm, CustomAttrUse **list,
                                  Token *ns, Token *name_tok, Node *args,
                                  int arg_count) {
    CustomAttrUse *use =
        arena_alloc(&vm->compiler.parser_arena, sizeof(CustomAttrUse));
    memset(use, 0, sizeof(CustomAttrUse));
    if (equal(ns, "cccc")) {
        use->name = arena_strndup(vm, name_tok->loc, name_tok->len);
    } else {
        size_t len = (size_t)ns->len + name_tok->len + 3;
        use->name  = arena_alloc(&vm->compiler.parser_arena, len);
        snprintf(use->name, len, "%.*s::%.*s", ns->len, ns->loc, name_tok->len,
                 name_tok->loc);
    }
    use->tok       = name_tok;
    use->args      = args;
    use->arg_count = arg_count;

    append_custom_attr_list(list, use);
    return use;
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

void warn_empty_declaration(VirtualMachine *vm, Token *tok, Token *end,
                            Type *basety, const VarAttr *attr) {
    // Attributes alone are an attribute declaration or statement.
    for (;;) {
        if (equal(tok, "__extension__"))
            tok = tok->next;
        else if (equal(tok, "__attribute__"))
            tok = skip_paren_group(vm, tok->next);
        else if (equal(tok, "[") && equal(tok->next, "["))
            tok = skip_c23_attr_group(tok);
        else
            break;
    }
    if (tok == end)
        return;

    if (attr->is_typedef) {
        warn_tok(vm, tok, CCCC_WARN_EMPTY_DECLARATION,
                 "typedef requires a name");
    } else if (!attr->declares_tag) {
        warn_tok(vm, tok, CCCC_WARN_EMPTY_DECLARATION,
                 "declaration does not declare anything");
    } else {
        const char *ignored = attr->is_static      ? "static"
                              : attr->is_extern    ? "extern"
                              : attr->is_tls       ? "_Thread_local"
                              : attr->is_inline    ? "inline"
                              : basety->is_const   ? "const"
                              : basety->is_volatile ? "volatile"
                              : basety->is_atomic  ? "_Atomic"
                                                   : NULL;
        if (ignored)
            warn_tok(vm, tok, CCCC_WARN_EMPTY_DECLARATION,
                     "'%s' ignored on this declaration", ignored);
    }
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
        return is_typename(vm, tok) && !cc_is_construction_stmt(vm, tok);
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
    return is_typename(vm, tok) && !cc_is_construction(vm, tok);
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
    Node  head = {};
    Node *cur  = &head;
    while (!equal(tok, ")")) {
        if (cur != &head)
            tok = skip(vm, tok, ",");
        Node *arg = assign(vm, &tok, tok);
        cur = cur->next = arg;
        (*arg_count)++;
    }
    *args = head.next;
    return tok->next;
}

static MacroFn *attr_use_handler(VirtualMachine *vm, CustomAttrUse *use) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        for (int i = 0; i < m->attribute_names.len; i++)
            if (!strcmp(m->attribute_names.data[i], use->name))
                return m;
    return NULL;
}

static void run_custom_attrs(VirtualMachine *vm, CustomAttrUse *attrs,
                             AttrTargetKind kind, char *name, Type *ty,
                             Obj *obj, Token *tok, Member *mem, Type *owner,
                             int param_index) {
    // A type parsed early, for GetType, has its handlers run at its declaration.
    if (vm->compiler.comptime.in_index_splice &&
        (kind == ATTR_TARGET_TYPE || kind == ATTR_TARGET_TYPEDEF ||
         kind == ATTR_TARGET_MEMBER))
        return;
    for (CustomAttrUse *use = attrs; use; use = use->next) {
        if (use->handled)
            continue;
        MacroFn *pm = attr_use_handler(vm, use);
        if (!pm)
            error_tok(vm, use->tok, "undefined custom attribute '%s'",
                      use->name);

        AttrTarget *target =
            arena_alloc(&vm->compiler.parser_arena, sizeof(AttrTarget));
        memset(target, 0, sizeof(AttrTarget));
        target->kind = kind;
        target->name = name;
        char *colons      = strstr(use->name, "::");
        target->attr_name = colons ? colons + 2 : use->name;
        target->attr_ns =
            colons ? arena_strndup(vm, use->name, (int)(colons - use->name))
                   : "cccc";
        target->ty   = ty;
        target->obj  = obj;
        target->tok  = tok ? tok : use->tok;
        target->mem   = mem;
        target->owner = owner;
        target->param_index = param_index;
        target->raw         = use->raw;
        cc_execute_attribute_macro(vm, pm, use->tok, target, use->args,
                                   use->arg_count);
    }
}

// The first unhandled attributes on the pointers an array's elements are.
static CustomAttrUse *element_attrs(Type *ty) {
    if (!ty || (ty->kind != TY_ARRAY && ty->kind != TY_VLA))
        return NULL;
    while (ty->kind == TY_ARRAY || ty->kind == TY_VLA)
        ty = ty->base;
    for (; ty->kind == TY_PTR; ty = ty->base)
        if (has_unhandled_attrs(type_attrs(ty)->custom_attrs))
            return type_attrs(ty)->custom_attrs;
    return NULL;
}

// Runs those, one level at a time, with the element pointer as the target type.
static void run_element_attrs(VirtualMachine *vm, Type *ty,
                              AttrTargetKind kind, char *name, Obj *obj,
                              Token *tok, Member *mem, Type *owner) {
    if (!element_attrs(ty))
        return;
    while (ty->kind == TY_ARRAY || ty->kind == TY_VLA)
        ty = ty->base;
    for (; ty->kind == TY_PTR; ty = ty->base)
        run_custom_attrs(vm, type_attrs(ty)->custom_attrs, kind, name, ty, obj,
                         tok, mem, owner, 0);
}

// Runs the attributes of the array types `ty` points at, as `int (*r)[4] @x`
// writes, with each as the target type.
static void run_pointee_attrs(VirtualMachine *vm, Type *ty,
                              AttrTargetKind kind, char *name, Obj *obj,
                              Token *tok, Member *mem, Type *owner,
                              int param_index) {
    bool pointee = false;
    for (; ty && (ty->kind == TY_PTR || ty->kind == TY_ARRAY ||
                  ty->kind == TY_VLA);
         ty = ty->base) {
        if (ty->kind == TY_PTR)
            pointee = true;
        else if (pointee && has_unhandled_attrs(type_attrs(ty)->custom_attrs))
            run_custom_attrs(vm, type_attrs(ty)->custom_attrs, kind, name, ty,
                             obj, tok, mem, owner, param_index);
    }
}

static CustomAttrUse *pointee_attrs(Type *ty) {
    bool pointee = false;
    for (; ty && (ty->kind == TY_PTR || ty->kind == TY_ARRAY ||
                  ty->kind == TY_VLA);
         ty = ty->base) {
        if (ty->kind == TY_PTR)
            pointee = true;
        else if (pointee && has_unhandled_attrs(type_attrs(ty)->custom_attrs))
            return type_attrs(ty)->custom_attrs;
    }
    return NULL;
}

bool has_custom_attrs(Type *ty, VarAttr *attr) {
    return (ty && type_attrs(ty)->custom_attrs) || (attr && attr->custom_attrs);
}

void run_decl_custom_attrs(VirtualMachine *vm, Type *ty, VarAttr *attr,
                           AttrTargetKind kind, char *name, Type *target_ty,
                           Obj *obj, Token *tok) {
    run_pending_attrs(vm);
    if (attr && attr->custom_attrs)
        run_custom_attrs(vm, attr->custom_attrs, kind, name, target_ty, obj,
                         tok, NULL, NULL, 0);
    if (ty && type_attrs(ty)->custom_attrs)
        run_custom_attrs(vm, type_attrs(ty)->custom_attrs, kind, name,
                         target_ty, obj, tok, NULL, NULL, 0);
    if (kind == ATTR_TARGET_GLOBAL || kind == ATTR_TARGET_TYPEDEF)
        run_element_attrs(vm, target_ty, kind, name, obj, tok, NULL, NULL);
    if (kind == ATTR_TARGET_GLOBAL || kind == ATTR_TARGET_TYPEDEF)
        run_pointee_attrs(vm, target_ty, kind, name, obj, tok, NULL, NULL, 0);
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

bool has_unhandled_attrs(CustomAttrUse *list) {
    for (; list; list = list->next)
        if (!list->handled)
            return true;
    return false;
}

void resolve_attr_args(VirtualMachine *vm, CustomAttrUse *use) {
    int saved                    = vm->compiler.defer_attr_args;
    vm->compiler.defer_attr_args = 0;
    for (; use; use = use->next) {
        if (!use->args_tok)
            continue;
        Token *args   = use->args_tok;
        use->args_tok = NULL;
        parse_custom_attr_args(vm, use->tok, args, &use->args, &use->arg_count);
    }
    vm->compiler.defer_attr_args = saved;
}

// Parses the arguments queued on every pointer and array level of `ty`, and on
// its return type, in the current scope.
void resolve_type_attr_args(VirtualMachine *vm, Type *ty) {
    for (; ty; ty = ty->kind == TY_FUNC || ty->kind == TY_BLOCK ? ty->return_ty
                                                                : ty->base)
        resolve_attr_args(vm, type_attrs(ty)->custom_attrs);
}

static void declare_member_names(VirtualMachine *vm, Member *m) {
    for (; m; m = m->next) {
        if (!m->name) {
            if (m->ty->kind == TY_STRUCT || m->ty->kind == TY_UNION)
                declare_member_names(vm, type_agg(m->ty)->members);
            continue;
        }
        Obj *var            = arena_alloc(&vm->compiler.parser_arena,
                                          sizeof(Obj));
        memset(var, 0, sizeof(Obj));
        var->ty             = m->ty;
        var->align          = m->ty->align;
        var->is_local       = true;
        var->is_proto_param = true;
        var->offset         = -1; // a member, not a parameter
        var->name = arena_strndup(vm, m->name->loc, m->name->len);
        push_scope(vm, m->name->loc, m->name->len)->var = var;
    }
}

static Type *anonymous_member(Member *m) {
    return !m->name && (m->ty->kind == TY_STRUCT || m->ty->kind == TY_UNION)
               ? m->ty
               : NULL;
}

static bool has_queued_args(CustomAttrUse *use) {
    for (; use; use = use->next)
        if (use->args_tok)
            return true;
    return false;
}

static bool members_have_queued_args(Member *members) {
    for (Member *m = members; m; m = m->next) {
        if (has_queued_args(m->custom_attrs))
            return true;
        for (Type *t = m->ty; t; t = t->base)
            if (has_queued_args(type_attrs(t)->custom_attrs))
                return true;
        Type *inner = anonymous_member(m);
        if (inner && members_have_queued_args(type_agg(inner)->members))
            return true;
    }
    return false;
}

static void resolve_queued_args(VirtualMachine *vm, Member *members) {
    for (Member *m = members; m; m = m->next) {
        resolve_attr_args(vm, m->custom_attrs);
        resolve_type_attr_args(vm, m->ty);
        Type *inner = anonymous_member(m);
        if (inner)
            resolve_queued_args(vm, type_agg(inner)->members);
    }
}

// Parses the member attribute arguments queued in a struct or union body and
// its anonymous members, where every member of it can be named.
void resolve_member_attr_args(VirtualMachine *vm, Member *members) {
    if (!members_have_queued_args(members))
        return;
    enter_scope(vm);
    declare_member_names(vm, members);
    resolve_queued_args(vm, members);
    leave_scope(vm);
}

static PendingAttrs *queue_attrs(VirtualMachine *vm) {
    PendingAttrs *p =
        arena_alloc(&vm->compiler.parser_arena, sizeof(PendingAttrs));
    memset(p, 0, sizeof(PendingAttrs));
    if (vm->compiler.pending_attrs_tail)
        vm->compiler.pending_attrs_tail->next = p;
    else
        vm->compiler.pending_attrs = p;
    vm->compiler.pending_attrs_tail = p;
    return p;
}

// An object's attribute arguments may name it (`int *p @bounds(p, p + 4)`), so
// they are queued unparsed until it is in scope.
Type *object_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                        Type *basety, DeclName *dn, bool defer) {
    vm->compiler.defer_attr_args += defer;
    Type *ty = declarator(vm, rest, tok, basety, dn);
    vm->compiler.defer_attr_args -= defer;
    // A function's own wait for run_fn_custom_attrs.
    if (ty->kind == TY_FUNC)
        resolve_type_attr_args(vm, ty->return_ty);
    return ty;
}

// The specifiers of a declaration. The arguments of its attributes stay queued
// for the caller, because a function's may name its parameters.
Type *object_declspec(VirtualMachine *vm, Token **rest, Token *tok,
                      VarAttr *attr) {
    vm->compiler.defer_attr_args++;
    Type *ty = declspec(vm, rest, tok, attr);
    vm->compiler.defer_attr_args--;
    if (attr->auto_tok && !attr->is_auto && !vm->compiler.current_fn &&
        vm->compiler.c_std >= CCCC_STD_C23)
        error_tok(vm, attr->auto_tok,
                  "'auto' beside a type is not allowed at file scope");
    resolve_type_attr_args(vm, ty);
    return ty;
}

void queue_region_attr(VirtualMachine *vm, CustomAttrUse *use,
                       AttrTargetKind kind, char *name, Type *ty, Obj *obj,
                       Token *tok, Member *mem, Type *owner, int param_index) {
    PendingAttrs *p = queue_attrs(vm);
    p->region       = use;
    p->kind         = kind;
    p->name         = name;
    p->ty           = ty;
    p->obj          = obj;
    p->tok          = tok;
    p->mem          = mem;
    p->owner        = owner;
    p->param_index  = param_index;
}

// Where a token was expanded from. The copies an early parse for GetType works
// on are the token they copy.
static Token *expanded_from(Token *tok) {
    Token *from = tok->origin;
    while (from && from->loc == tok->loc)
        from = from->origin;
    return from;
}

// Whether two tokens are one place in the source. A macro such as va_arg
// repeats its arguments.
static bool same_written_token(Token *a, Token *b) {
    while (a && b && a->loc == b->loc) {
        a = expanded_from(a);
        b = expanded_from(b);
    }
    return !a && !b;
}

static bool type_name_attrs_queued(VirtualMachine *vm, Token *tok) {
    for (PendingAttrs *p = vm->compiler.pending_attrs; p; p = p->next)
        if (p->kind == ATTR_TARGET_TYPE_NAME && same_written_token(p->tok, tok))
            return true;
    return false;
}

// Queues the handlers of the attributes on the pointers a type name writes.
// The type's own list is marked handled, so a declaration that takes the type
// (`typeof(int *@x) p;`) does not run them again; a type name that is parsed
// twice queues them once.
void queue_type_name_attrs(VirtualMachine *vm, Type *ty) {
    // No handler runs for a declaration in comptime code either.
    if (vm->compiler.in_type_lookahead || vm->compiler.comptime.in_macro_mode)
        return;
    for (; ty; ty = ty->kind == TY_FUNC || ty->kind == TY_BLOCK ? ty->return_ty
                                                                : ty->base) {
        CustomAttrUse *uses = type_attrs(ty)->custom_attrs;
        if (!has_unhandled_attrs(uses))
            continue;
        resolve_attr_args(vm, uses);
        if (!type_name_attrs_queued(vm, uses->tok))
            queue_region_attr(vm, clone_custom_attr_list(vm, uses),
                              ATTR_TARGET_TYPE_NAME, NULL, ty, NULL, uses->tok,
                              NULL, NULL, 0);
        for (CustomAttrUse *use = uses; use; use = use->next)
            use->handled = true;
    }
}

static void queue_written_local_attrs(VirtualMachine *vm, Obj *var,
                                      CustomAttrUse *attrs) {
    resolve_type_attr_args(vm, var->ty);
    resolve_attr_args(vm, attrs);
    CustomAttrUse *first =
        has_unhandled_attrs(attrs) ? attrs : element_attrs(var->ty);
    if (!first)
        first = pointee_attrs(var->ty);
    if (!first)
        return;
    if (vm->compiler.comptime.in_macro_mode)
        error_tok(vm, first->tok,
                  "custom attributes are not supported on locals in comptime "
                  "code");
    PendingAttrs *p = queue_attrs(vm);
    p->local        = var;
    p->local_attrs  = attrs;
}

// The written attributes' handlers run before the region's.
void queue_local_attrs(VirtualMachine *vm, Obj *var, CustomAttrUse *attrs) {
    queue_written_local_attrs(vm, var, attrs);
    cc_region_declaration(vm, ATTR_TARGET_LOCAL,
                          var->display_name ? var->display_name : var->name,
                          var->ty, var, var->tok, NULL, NULL, 0);
}

static void queue_written_member_attrs(VirtualMachine *vm, Member *mem,
                                       Type *owner) {
    if (!has_unhandled_attrs(mem->custom_attrs) && !element_attrs(mem->ty) &&
        !pointee_attrs(mem->ty))
        return;
    PendingAttrs *p = queue_attrs(vm);
    p->mem          = mem;
    p->owner        = owner;
}

static bool same_struct(Type *a, Type *b) {
    while (a->origin)
        a = a->origin;
    while (b->origin)
        b = b->origin;
    return a == b;
}

// `typedef struct { ... } T;` names the functions written in the body.
void name_pending_struct(VirtualMachine *vm, Type *ty, Token *name) {
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        return;
    for (PendingStruct *p = vm->compiler.pending_structs; p; p = p->next)
        if (!p->typedef_name && same_struct(p->owner, ty))
            p->typedef_name = name;
}

void queue_member_attrs(VirtualMachine *vm, Member *mem, Type *owner) {
    queue_written_member_attrs(vm, mem, owner);
    Token *at = mem->name ? mem->name : mem->tok;
    if (at && tok_state(at)->regions)
        cc_region_declaration(vm, ATTR_TARGET_MEMBER,
                              mem->name ? arena_strndup(vm, mem->name->loc,
                                                        mem->name->len)
                                        : NULL,
                              mem->ty, NULL, at, mem, owner, 0);
}

static void run_declared_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty);

// Runs the handlers of every queued local, member and block-scope
// declaration. Called once the enclosing
// file-scope declaration is complete, so layout is final and a handler never
// runs inside a half-parsed struct or function.
void run_pending_attrs(VirtualMachine *vm) {
    // A handler compiles the comptime program, whose own parse reaches this
    // again: only the outermost drain runs handlers.
    if (vm->compiler.comptime.in_macro_mode || vm->compiler.draining_attrs ||
        vm->compiler.current_fn)
        return;
    vm->compiler.draining_attrs = true;
    while (vm->compiler.pending_attrs) {
        PendingAttrs *p             = vm->compiler.pending_attrs;
        vm->compiler.pending_attrs = p->next;
        if (!p->next)
            vm->compiler.pending_attrs_tail = NULL;
        if (p->prototype) {
            run_declared_attrs(vm, p->obj, p->prototype);
            continue;
        }
        if (p->region) {
            // A variable's type may be completed by its initializer.
            Type *ty = p->kind == ATTR_TARGET_LOCAL ||
                               p->kind == ATTR_TARGET_GLOBAL
                           ? p->obj->ty
                           : p->ty;
            run_custom_attrs(vm, p->region, p->kind, p->name, ty, p->obj,
                             p->tok, p->mem, p->owner, p->param_index);
            continue;
        }
        if (p->local) {
            Obj *var = p->local;
            run_custom_attrs(vm, p->local_attrs, ATTR_TARGET_LOCAL,
                             var->display_name ? var->display_name : var->name,
                             var->ty, var, var->tok, NULL, NULL, 0);
            run_element_attrs(vm, var->ty, ATTR_TARGET_LOCAL,
                              var->display_name ? var->display_name
                                                : var->name,
                              var, var->tok, NULL, NULL);
            run_pointee_attrs(vm, var->ty, ATTR_TARGET_LOCAL,
                              var->display_name ? var->display_name
                                                : var->name,
                              var, var->tok, NULL, NULL, 0);
            continue;
        }
        char *name = p->mem->name ? arena_strndup(vm, p->mem->name->loc,
                                                  p->mem->name->len)
                                  : NULL;
        run_custom_attrs(vm, p->mem->custom_attrs, ATTR_TARGET_MEMBER, name,
                         p->mem->ty, NULL,
                         p->mem->name ? p->mem->name : p->mem->tok, p->mem,
                         p->owner, 0);
        run_element_attrs(vm, p->mem->ty, ATTR_TARGET_MEMBER, name, NULL,
                          p->mem->name, p->mem, p->owner);
        run_pointee_attrs(vm, p->mem->ty, ATTR_TARGET_MEMBER, name, NULL,
                          p->mem->name, p->mem, p->owner, 0);
    }
    vm->compiler.draining_attrs = false;
}

// The first name in `n` that a call through the parameter list being parsed
// could not reach: a local, or a parameter of an enclosing list.
static Obj *unbindable_name(VirtualMachine *vm, Node *n) {
    if (!n)
        return NULL;
    if (n->kind == ND_VAR) {
        Obj *var = n->var;
        if (!var->is_local || (var->is_proto_param && var->offset < 0))
            return NULL;
        VarScope *here =
            find_var_in_current_scope(vm, var->name, strlen(var->name));
        return here && here->var == var ? NULL : var;
    }
    Obj *found = unbindable_name(vm, n->lhs);
    if (!found)
        found = unbindable_name(vm, n->rhs);
    for (Node *a = n->args; !found && a; a = a->next)
        found = unbindable_name(vm, a);
    if (!found && n->kind == ND_COND) {
        found = unbindable_name(vm, node_ctl(n)->cond);
        if (!found)
            found = unbindable_name(vm, node_ctl(n)->then);
        if (!found)
            found = unbindable_name(vm, node_ctl(n)->els);
    }
    return found;
}

// Attribute arguments, and the length of an attributed array parameter, may
// name globals and their own list's parameters.
void check_bound_names(VirtualMachine *vm, Type *params) {
    for (Type *p = params; p; p = p->next) {
        for (Type *t = p; t && type_takes_object_attrs(t); t = t->base)
            for (CustomAttrUse *u = type_attrs(t)->custom_attrs; u;
                 u = u->next) {
                Obj *bad = NULL;
                for (Node *a = u->args; !bad && a; a = a->next)
                    bad = unbindable_name(vm, a);
                if (!bad && t == p)
                    bad = unbindable_name(vm, type_arr(p)->param_bound);
                if (bad)
                    error_tok(vm, u->tok,
                              "'%s' cannot name '%s': a parameter's attribute "
                              "names globals and parameters of its own list",
                              u->name, bad->name);
            }
    }
}

void queue_param_attrs(VirtualMachine *vm, Type *fn, Token *tok) {
    PendingParamAttrs *p =
        arena_alloc(&vm->compiler.parser_arena, sizeof(PendingParamAttrs));
    p->fn                            = fn;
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

// Whether two attribute arguments read the same. Parameters and members
// compare by position and name, since declarations may rename parameters.
static bool attr_arg_equal(VirtualMachine *vm, Node *a, Node *b) {
    if (!a || !b)
        return a == b;
    if (a->kind != b->kind)
        return false;
    switch (a->kind) {
        case ND_NUM:
            return a->val == b->val && node_lit(a)->fval == node_lit(b)->fval;
        case ND_VAR:
            if (a->var->is_proto_param && b->var->is_proto_param)
                return a->var->offset == b->var->offset &&
                       (a->var->offset >= 0 ||
                        !strcmp(a->var->name, b->var->name));
            if (a->var->is_string_literal && b->var->is_string_literal)
                return a->var->ty->size == b->var->ty->size &&
                       !memcmp(a->var->init_data, b->var->init_data,
                               a->var->ty->size);
            return a->var == b->var;
        case ND_MEMBER:
            return a->member == b->member &&
                   attr_arg_equal(vm, a->lhs, b->lhs);
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_NEG:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_SHL:
        case ND_SHR:
        case ND_ADDR:
        case ND_DEREF:
        case ND_CAST:
            return attr_arg_equal(vm, a->lhs, b->lhs) &&
                   attr_arg_equal(vm, a->rhs, b->rhs);
        default:
            return false;
    }
}

static bool attr_use_equal(VirtualMachine *vm, CustomAttrUse *a,
                           CustomAttrUse *b) {
    if (a->arg_count != b->arg_count)
        return false;
    Token *s = a->raw, *t = b->raw;
    while (s && t && s->kind != TK_EOF && s->len == t->len &&
           !memcmp(s->loc, t->loc, (size_t)s->len))
        s = s->next, t = t->next;
    if ((s && s->kind != TK_EOF) || (t && t->kind != TK_EOF))
        return false;
    for (Node *x = a->args, *y = b->args; x; x = x->next, y = y->next)
        if (!attr_arg_equal(vm, x, y))
            return false;
    return true;
}

static bool has_level_attrs(Type *ty) {
    for (; ty && type_takes_object_attrs(ty); ty = ty->base)
        if (type_attrs(ty)->custom_attrs)
            return true;
    if (ty && (ty->kind == TY_FUNC || ty->kind == TY_BLOCK))
        for (Type *p = ty->params; p; p = p->next)
            if (has_level_attrs(p))
                return true;
    return false;
}

static void merge_type_attrs(VirtualMachine *vm, Type *into, Type *from,
                             const char *what, const char *name);

// A copy of the function or block type `into` with the attributes of `from`'s
// parameters.
static Type *merge_fn_params(VirtualMachine *vm, Type *into, Type *from,
                             const char *name) {
    into = copy_type(vm, into);
    Type head = {}, *cur = &head;
    Type *q = from->params;
    for (Type *p = into->params; p; p = p->next) {
        cur = cur->next = copy_type(vm, p);
        if (q) {
            merge_type_attrs(vm, cur, q, "parameter", name);
            q = q->next;
        }
    }
    into->params = head.next;
    return into;
}

// Adds to `into`, which the caller owns, the attributes of `from` it lacks, at
// every pointer level. A repeated one must agree, and its handler does not run
// again.
static void merge_type_attrs(VirtualMachine *vm, Type *into, Type *from,
                             const char *what, const char *name) {
    for (CustomAttrUse *use = type_attrs(from)->custom_attrs; use;
         use = use->next) {
        CustomAttrUse *have = type_attrs(into)->custom_attrs;
        while (have && strcmp(have->name, use->name))
            have = have->next;
        if (have == use)
            continue;
        if (have) {
            if (!attr_use_equal(vm, have, use))
                error_tok(vm, use->tok,
                          "%s attribute '%s' conflicts with an earlier "
                          "declaration of '%s'",
                          what, use->name, name);
            use->handled = true;
            continue;
        }
        CustomAttrUse *copy = arena_alloc(&vm->compiler.parser_arena,
                                          sizeof(CustomAttrUse));
        *copy               = *use;
        copy->next          = NULL;
        // A copied type shares its list with the original.
        TypeAttrs *attrs = type_attrs_mut(vm, into);
        attrs->custom_attrs =
            clone_custom_attr_list(vm, attrs->custom_attrs);
        append_custom_attr_list(&attrs->custom_attrs, copy);
    }
    if (into->kind == from->kind && type_takes_object_attrs(into) &&
        into->base != from->base && has_level_attrs(from->base)) {
        into->base = copy_type(vm, into->base);
        merge_type_attrs(vm, into->base, from->base, what, name);
    }
    if (into->kind == TY_PTR && from->kind == TY_PTR &&
        into->base->kind == from->base->kind &&
        (into->base->kind == TY_FUNC || into->base->kind == TY_BLOCK) &&
        into->base != from->base && has_level_attrs(from->base))
        into->base = merge_fn_params(vm, into->base, from->base, name);
    if (into->kind == TY_BLOCK && from->kind == TY_BLOCK &&
        into->params != from->params && has_level_attrs(from))
        into->params = merge_fn_params(vm, into, from, name)->params;
}

// Merges the attributes on the type of a redeclared object or return value.
Type *merge_decl_type_attrs(VirtualMachine *vm, Type *into, Type *from,
                            const char *what, const char *name) {
    if (into == from || into->kind != from->kind ||
        (!type_takes_object_attrs(into) && into->kind != TY_BLOCK) ||
        !has_level_attrs(from))
        return into;
    into = copy_type(vm, into);
    merge_type_attrs(vm, into, from, what, name);
    return into;
}

// Takes the queued attributes of `decl_ty`'s parameter list for the function
// `fn` it declares, and merges them and the return type's onto fn's canonical
// type.
void claim_param_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty) {
    if (fn->ty != decl_ty)
        fn->ty->return_ty = merge_decl_type_attrs(
            vm, fn->ty->return_ty, decl_ty->return_ty, "return", fn->name);

    PendingParamAttrs **pp = &vm->compiler.pending_param_attrs;
    while (*pp && (*pp)->fn->params != decl_ty->params)
        pp = &(*pp)->next;
    if (!*pp)
        return;
    *pp         = (*pp)->next;

    Type *canon = fn->ty;
    if (canon == decl_ty)
        return;
    Type *cp = canon->params;
    for (Type *p = decl_ty->params; p; p = p->next) {
        if (!cp && type_attrs(p)->custom_attrs)
            error_tok(vm, type_attrs(p)->custom_attrs->tok,
                      "parameter attributes need a prior declaration with a "
                      "parameter list");
        if (cp) {
            merge_type_attrs(vm, cp, p, "parameter", fn->name);
            if (type_arr(p)->param_bound && !type_arr(cp)->param_bound)
                type_arr_mut(vm, cp)->param_bound = type_arr(p)->param_bound;
        }
        cp = cp ? cp->next : NULL;
    }
}

// The handlers of the attributes on the parameters `written`, of the function
// type `canon`.
static void run_params(VirtualMachine *vm, Type *written, Type *canon) {
    Type *cp    = canon->params;
    int   index = 0;
    for (Type *p = written; p && cp; p = p->next, cp = cp->next, index++) {
        for (Type *t = p->kind == TY_PTR ? p->base : NULL;
             t && t->kind == TY_PTR; t = t->base)
            if (type_attrs(t)->custom_attrs)
                run_custom_attrs(vm, type_attrs(t)->custom_attrs,
                                 ATTR_TARGET_PARAM, NULL, t, NULL,
                                 type_attrs(t)->custom_attrs->tok, NULL,
                                 canon, index);
        char *name = cp->param_name ? arena_strndup(vm, cp->param_name->loc,
                                                    cp->param_name->len)
                                    : NULL;
        run_pointee_attrs(vm, p, ATTR_TARGET_PARAM, name, NULL, cp->param_name,
                          NULL, canon, index);
        CustomAttrUse *uses = type_attrs(p)->custom_attrs;
        if (uses)
            run_custom_attrs(vm, uses, ATTR_TARGET_PARAM, name, cp, NULL,
                             cp->param_name ? cp->param_name : uses->tok, NULL,
                             canon, index);
    }
}

// What handlers are told a function is called.
static char *written_name(Obj *fn) {
    return fn->is_block ? "block" : fn->name;
}

static void run_declared_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty) {
    for (Type *t = decl_ty->return_ty; t && t->kind == TY_PTR; t = t->base)
        if (type_attrs(t)->custom_attrs)
            run_custom_attrs(vm, type_attrs(t)->custom_attrs,
                             ATTR_TARGET_RETURN, written_name(fn), t, fn, fn->tok,
                             NULL, fn->ty, 0);
    run_pointee_attrs(vm, decl_ty->return_ty, ATTR_TARGET_RETURN, written_name(fn), fn,
                      fn->tok, NULL, fn->ty, 0);
    run_params(vm, decl_ty->params, fn->ty);
}

// Runs the handlers of the attributes written on `decl_ty`'s parameters, once
// claim_param_attrs has merged them onto fn's canonical type. One declared in a
// function waits until that function is complete.
void run_param_custom_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty) {
    if (vm->compiler.comptime.in_macro_mode || vm->compiler.draining_attrs)
        return;
    if (vm->compiler.current_fn) {
        PendingAttrs *p = queue_attrs(vm);
        p->prototype    = decl_ty;
        p->obj          = fn;
        return;
    }
    // A handler's comptime program parses declarations of its own.
    vm->compiler.draining_attrs = true;
    run_declared_attrs(vm, fn, decl_ty);
    vm->compiler.draining_attrs = false;
}

// Parses the arguments queued on a function's own attributes, which may name its
// parameters.
static void resolve_fn_attr_args(VirtualMachine *vm, Type *fn_ty,
                                 CustomAttrUse *own, CustomAttrUse *after) {
    if (!has_queued_args(own) && !has_queued_args(after))
        return;
    enter_scope(vm);
    int index = 0;
    for (Type *p = fn_ty->params; p; p = p->next, index++) {
        if (!p->param_name)
            continue;
        Obj *var = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
        memset(var, 0, sizeof(Obj));
        var->ty             = p;
        var->align          = p->align;
        var->is_local       = true;
        var->is_proto_param = true;
        var->offset         = index;
        var->name =
            arena_strndup(vm, p->param_name->loc, p->param_name->len);
        push_scope(vm, p->param_name->loc, p->param_name->len)->var = var;
    }
    resolve_attr_args(vm, own);
    resolve_attr_args(vm, after);
    leave_scope(vm);
}

// Keeps the uses in `from` that `fn` does not have, for comptime readers.
static void keep_fn_attrs(VirtualMachine *vm, Obj *fn, CustomAttrUse *from) {
    for (CustomAttrUse *use = from; use; use = use->next) {
        CustomAttrUse *have = obj_fn(fn)->custom_attrs;
        while (have && (strcmp(have->name, use->name) ||
                        !attr_use_equal(vm, have, use)))
            have = have->next;
        if (have)
            continue;
        CustomAttrUse *copy =
            arena_alloc(&vm->compiler.parser_arena, sizeof(CustomAttrUse));
        *copy      = *use;
        copy->next = NULL;
        append_custom_attr_list(&obj_fn_mut(vm, fn)->custom_attrs, copy);
    }
}

static StructFnDecl *struct_fn_decl(VirtualMachine *vm, Token *name) {
    return hashmap_get_int(&vm->compiler.struct_fn_decls,
                           (long long)(intptr_t)name);
}

static bool ran_early(Obj *fn, CustomAttrUse *use, Type *owner) {
    for (EarlyAttr *e = obj_fn(fn)->early_attrs; e; e = e->next)
        if (e->owner == owner && same_written_token(e->tok, use->tok))
            return true;
    return false;
}

// Runs the function's own handlers that ask for it before the body is parsed.
// On a function of a struct each runs once, though its declaration, its
// definition and an early parse of the struct all carry the mark.
void run_early_fn_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty,
                        VarAttr *attr, Token *name) {
    CustomAttrUse *lists[] = {attr->custom_attrs,
                              type_attrs(decl_ty)->custom_attrs};
    StructFnDecl  *decl    = struct_fn_decl(vm, name);
    for (int i = 0; i < 2; i++)
        for (CustomAttrUse *use = lists[i]; use; use = use->next) {
            MacroFn *pm = attr_use_handler(vm, use);
            if (use->handled || !pm || !attr_handler_has(pm, "before_body"))
                continue;
            if (decl && ran_early(fn, use, decl->owner)) {
                use->handled = true;
                continue;
            }
            CustomAttrUse one = *use;
            one.next          = NULL;
            resolve_fn_attr_args(vm, decl_ty, &one, NULL);
            run_custom_attrs(vm, &one, ATTR_TARGET_FUNCTION, fn->name, fn->ty,
                             fn, fn->tok, NULL, NULL, 0);
            one.next    = use->next;
            one.handled = true;
            *use        = one;
            if (decl) {
                EarlyAttr *e =
                    arena_alloc(&vm->compiler.parser_arena, sizeof(*e));
                *e = (EarlyAttr){obj_fn(fn)->early_attrs, use->tok,
                                 decl->owner};
                obj_fn_mut(vm, fn)->early_attrs = e;
            }
        }
}

// Runs the handlers of every attribute on a declaration of `fn`: on its
// parameters, its result and itself.
void run_fn_custom_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty,
                         VarAttr *attr, Token *name) {
    CustomAttrUse *after = type_attrs(decl_ty)->custom_attrs;
    resolve_fn_attr_args(vm, decl_ty, attr->custom_attrs, after);
    keep_fn_attrs(vm, fn, attr->custom_attrs);
    keep_fn_attrs(vm, fn, after);
    // The definition, or the declaration an early parse stands for, runs them.
    StructFnDecl *decl = struct_fn_decl(vm, name);
    if (decl && !decl->is_body &&
        (decl->has_body || vm->compiler.comptime.in_index_splice)) {
        for (CustomAttrUse *use = attr->custom_attrs; use; use = use->next)
            use->handled = true;
        for (CustomAttrUse *use = after; use; use = use->next)
            use->handled = true;
    }
    run_param_custom_attrs(vm, fn, decl_ty);
    run_decl_custom_attrs(vm, decl_ty, attr, ATTR_TARGET_FUNCTION, fn->name,
                          fn->ty, fn, fn->tok);
}

// Queues the region handlers of a function declaration: of the function, its
// return value and each parameter.
void region_function(VirtualMachine *vm, Obj *fn, Type *decl_ty, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode || !cc_has_region_handlers(vm))
        return;
    cc_region_declaration(vm, ATTR_TARGET_FUNCTION, written_name(fn), fn->ty, fn, tok,
                          NULL, NULL, 0);
    cc_region_declaration(vm, ATTR_TARGET_RETURN, written_name(fn),
                          fn->ty->return_ty, fn, tok, NULL, fn->ty, 0);
    Type *cp    = fn->ty->params;
    int   index = 0;
    for (Type *p = decl_ty->params; p && cp;
         p = p->next, cp = cp->next, index++) {
        Token *name = p->param_name ? p->param_name : cp->param_name;
        cc_region_declaration(vm, ATTR_TARGET_PARAM,
                              name ? arena_strndup(vm, name->loc, name->len)
                                   : NULL,
                              cp, NULL,
                              p->param_name ? p->param_name : p->param_name_pos,
                              NULL, fn->ty, index);
    }
}

// A parameter list still queued once its file-scope declaration is complete
// belongs to a function type: a pointer's, a typedef's or a cast's.
void run_fn_type_attrs(VirtualMachine *vm) {
    if (vm->compiler.comptime.in_macro_mode) {
        vm->compiler.pending_param_attrs = NULL;
        return;
    }
    if (vm->compiler.draining_attrs || vm->compiler.current_fn)
        return;
    while (vm->compiler.pending_param_attrs) {
        PendingParamAttrs *p             = vm->compiler.pending_param_attrs;
        vm->compiler.pending_param_attrs = p->next;
        vm->compiler.draining_attrs      = true;
        run_params(vm, p->fn->params, p->fn);
        vm->compiler.draining_attrs = false;
    }
}

// generic programmatic attribute application for AST-generated
// Objs. Parses attr_text as though it appeared in [[attr_text]] in source and
// applies it to fn. Handles mode attrs (test/build/…), standard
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
            t->line_final = site_tok->line_final;
        }
    }

    // Try mode attributes (test/build/test_setup/test_teardown).
    // emit_scan=true: register records but do NOT re-extract as a comptime
    // function.
    Token *tok_ptr = toks;
    if (try_extract_attr_macro(vm, &tok_ptr, /*emit_scan=*/true)) {
        check_test_params(vm, fn->name, fn->ty, toks->file,
                          site_tok ? site_tok : toks);
        resolve_test_returns(vm, fn->name, fn->ty ? fn->ty->return_ty : NULL);
        return;
    }

    // Try standard C23 / GNU attributes.  Both parsers fill a VarAttr and
    // advance past the attribute syntax; custom @attrs land in
    // VarAttr.custom_attrs.
    VarAttr attr  = {.after_fn_declarator = true};
    Token  *after = toks;
    if (equal(after, "[") && after->next && equal(after->next, "["))
        after = c23_attribute_list(vm, after, NULL, &attr);
    else if (equal(after, "__attribute__"))
        after = attribute_list(vm, after, NULL, &attr);

    bool has_std = attr.is_maybe_unused || attr.is_deprecated ||
                   attr.is_noreturn || attr.is_nodiscard || attr.is_pure ||
                   attr.is_func_const || attr.format_style || attr.cleanup_fn ||
                   attr.align > 0;
    bool has_custom  = attr.custom_attrs != NULL;
    bool has_linkage = attr.opaque || attr.is_weak || attr.alias_target;

    if (!has_std && !has_custom && !has_linkage && !attr.operators)
        error_tok(vm, site_tok ? site_tok : toks,
                  "AddAttribute: unrecognized attribute '%s'", attr_text);

    if (has_std) {
        fn->ty = apply_var_attrs_to_type(vm, fn->ty, &attr);
        if (attr.align > 0)
            fn->align = attr.align;
    }
    if (has_linkage)
        obj_add_linkage(vm, fn, attr.opaque, attr.is_weak, attr.alias_target);
    cc_bind_operators(vm, fn, &attr);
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

    // on a miss during the comptime parse, ask the demand-driven
    // declaration index to splice a matching struct/union/enum tag in, then
    // retry once. Note find_tag_in_current_scope (below) -- the redefinition
    // check -- is deliberately NOT hooked; splicing must never make a fresh
    // declaration look like a collision with something not actually there
    // yet.
    if ((vm->compiler.comptime.in_macro_mode || vm->compiler.comptime.comptime_splice_active) &&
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

// What `name` already means where it is being declared. A function body's
// outermost block shares the scope of its parameters.
VarScope *find_var_in_declaring_scope(VirtualMachine *vm, char *name,
                                      int name_len) {
    VarScope *vs = find_var_in_current_scope(vm, name, name_len);
    Scope    *up = vm->compiler.scope ? vm->compiler.scope->next : NULL;
    return !vs && up && up->holds_params ? scope_find_var(up, name, name_len)
                                         : vs;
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

Node *cc_find_dependent_call(Node *n) {
    if (!n || n->kind == ND_MACRO_CALL)
        return n;
    Node *found = NULL;
    Node *kids[] = {n->lhs, n->rhs, node_ctl(n)->then, node_ctl(n)->els};
    for (int i = 0; i < 4 && !found; i++)
        found = cc_find_dependent_call(kids[i]);
    for (Node *s = n->body; s && !found; s = s->next)
        found = cc_find_dependent_call(s);
    // A type-generic call is dependent through its arguments.
    bool generic = n->kind == ND_FUNCALL && is_dependent(n->ty);
    for (Node *a = generic ? n->args : NULL; a && !found; a = a->next)
        found = cc_find_dependent_call(a);
    return found;
}

// For a place that has to know the type while parsing.
void cc_reject_dependent(VirtualMachine *vm, Node *node) {
    if (!node || !is_dependent(node->ty))
        return;
    Node *call = cc_find_dependent_call(node);
    error_tok(vm, call ? call->tok : node->tok,
              "the type of comptime call '%s' is not known until it expands; "
              "cast it to the type it returns",
              call ? node_misc(call)->macro_name : "?");
}

// A struct or union value can be neither read nor discarded while incomplete.
void require_complete_value(VirtualMachine *vm, Node *node) {
    if (node && node->ty &&
        (node->ty->kind == TY_STRUCT || node->ty->kind == TY_UNION) &&
        node->ty->size < 0)
        error_tok(vm, node->tok, "value of incomplete type");
}

Node *new_cast(VirtualMachine *vm, Node *expr, Type *ty) {
    add_type(vm, expr);
    require_complete_value(vm, expr);
    if (expr->ty && expr->ty->kind == TY_VOID && ty && ty->kind != TY_VOID)
        error_tok(vm, expr->tok, "void value not ignored as it ought to be");
    Node *node = arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
    memset(node, 0, sizeof(Node));
    node->kind = ND_CAST;
    node->tok  = expr->tok;
    node->lhs  = expr;
    node->ty   = copy_type(vm, ty);
    return node;
}

// VarScope (parse_internal.h) is a prefix-layout view of
// VarScopeNode (compiler_types.h) -- every allocation below allocates a VarScopeNode
// and hands back a VarScope* cast of it. This pins that invariant at
// compile time so the two can never drift again the way let them
// (see VarScopeNode's own doc comment for what that corrupted).
static_assert(offsetof(VarScopeNode, name) == sizeof(VarScope),
              "VarScope must be a layout prefix of VarScopeNode (they are "
              "cast between; see VarScopeNode's doc comment in compiler_types.h)");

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
// vm_types.h). NULL is treated as "not from an include" (the synthetic-token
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
    // a type declared in a file whose contents (directly or
    // transitively) use cccc-only routing syntax is never treated as
    // from_include -- serialize_program.c's native-backend re-emission filter
    // suppresses the raw #include of such a file, so its own definition
    // has to be serialized normally instead of relying on that #include
    // to supply it to the downstream compiler.
    // was `decl_tok->file != vm->compiler.primary_file`, which only
    // ever names input_files[0] (cc_preprocess/linker.c pin primary_file to
    // the *first* input file forever) -- so a typedef/struct/enum written
    // in input_files[1..N] (a non-primary translation unit) was wrongly
    // treated as header-supplied and its definition dropped from
    // a native build/-m output, even though nothing actually supplies it (its
    // own TU's directives were never replayed either -- see the matching
    // preprocess.c fix). cc_file_is_command_line_input() is the same test
    // already established for serialize_program.c's function passes.
    // __builtin_quote's Quote wrapper (reflection.c) tokenizes its
    // template string under the fixed pseudo-filename "<quote>" -- unlike
    // an included cccc/... header (genuinely from_include, must stay
    // suppressed here) there is no backing file at all for a Quote()d
    // template -- no downstream #include could ever supply this
    // definition. A struct/union/enum whose tag is only ever declared
    // inside a Quote()d template (the file-scope ND_BLOCK splice path,
    // macros.c) was wrongly treated as from_include and its definition
    // suppressed entirely, leaving every reference to the tag an
    // incomplete-type error. Matched by exact name, not a "<...>" prefix
    // (a "<...>" prefix test wrongly caught real headers too and undid the
    // AttrTarget/opaque-handle-collision fix).
    rec->from_include = token_is_from_include(vm, decl_tok);
    rec->file_path = decl_tok && decl_tok->file ? decl_tok->file->name : NULL;
    rec->in_system_header =
        decl_tok && decl_tok->file && decl_tok->file->is_system_header;
    for (EmitRange *r = decl_tok ? vm->compiler.emit_ranges : NULL; r; r = r->next)
        if (r->file == rec->file_path && decl_tok->line_no >= r->first &&
            decl_tok->line_no <= r->last)
            rec->in_emit_block = true;
    rec->next               = vm->compiler.type_names;
    vm->compiler.type_names = rec;
}

// marks the most-recently-created TypeNameRecord for `ty` as having
// been recorded at a real definition (see TypeNameRecord.defines_type,
// vm_types.h). Only meaningful called immediately after the record_type_name()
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

void obj_take_linkage(VirtualMachine *vm, Obj *obj, Type *ty) {
    const TypeAttrs *ta = type_attrs(ty);
    obj_add_linkage(vm, obj, ta->opaque, ta->weak, ta->alias_target);
    clear_linkage(vm, ty);
}

void obj_add_linkage(VirtualMachine *vm, Obj *obj, const OpaqueAttr *opaque,
                     bool weak, char *alias_target) {
    if (opaque)
        obj_attr_mut(vm, obj)->opaque =
            cc_opaque_merge(vm, obj_attr(obj)->opaque, opaque);
    obj->is_weak |= weak;
    if (alias_target)
        obj_attr_mut(vm, obj)->alias_target = alias_target;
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
    var->is_constructor  = ty->is_constructor;
    var->is_destructor   = ty->is_destructor;
    const TypeAttrs *ta  = type_attrs(ty);
    if (tok && tok_state(tok)->visibility)
        obj_attr_mut(vm, var)->pragma_visibility = tok_state(tok)->visibility;
    obj_take_linkage(vm, var, ty);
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
    push_scope(vm, name, name_len)->var = var;
    return var;
}

Obj *new_var(VirtualMachine *vm, char *name, int name_len, Type *ty) {
    return new_var_impl(vm, name, name_len, NULL, ty);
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
    // TODO(#532): a nested function that uses its parent's variables is called
    // without the parent's frame, and crashes.
    fn->is_live         = true;
    fn->is_root         = true;
}

// Only automatic variables have a scope to clean up; the attribute is ignored
// everywhere else. A NULL tok drops it silently.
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
    // every global built while compiling the comptime program (in
    // particular one spliced in on demand by comptime_index_splice's
    // CDK_OBJECT branch, src/cccc/macros.c) lands storage in the comptime
    // program's own data segment, not the runtime translation unit's -- see
    // is_macro_program_global's comment, ast.h.
    var->is_macro_program_global = vm->compiler.comptime.in_macro_mode;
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

// Deep-clones a side-effect-free expression subtree (no calls or statement
// expressions), so each use site owns its own nodes.
Node *clone_expr_node(VirtualMachine *vm, Node *n) {
    if (!n)
        return NULL;
    Node *c                   = node_clone(vm, n);
    c->next                   = NULL;
    c->lhs                    = clone_expr_node(vm, n->lhs);
    c->rhs                    = clone_expr_node(vm, n->rhs);
    node_ctl_mut(vm, c)->cond = clone_expr_node(vm, node_ctl(n)->cond);
    node_ctl_mut(vm, c)->then = clone_expr_node(vm, node_ctl(n)->then);
    node_ctl_mut(vm, c)->els  = clone_expr_node(vm, node_ctl(n)->els);
    return c;
}

// True when evaluating `n` has side effects. Recurses through every
// expression-level node kind; flags assignment (compound assignment and ++/--
// both lower to ND_ASSIGN, see to_assign()), function calls, and the atomic op
// kinds. Also recurses into ->then/->els: ND_COND (the ternary `cond ?
// then : els`) stores its two branches there, separately from ->lhs/->rhs, so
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
// ND_EXPR_STMT handling in macros.c). In statement position such a node splices
// in directly; in expression position it is a compile error, and it must never
// reach codegen as a bare expression (gen_expr has no arm for any of these
// kinds and would abort with an opaque "unsupported expression node kind N").
//
// Invariant: this set is exactly the node kinds gen_stmt() handles in
// src/core/codegen_stmt.c -- a kind that codegen treats as a statement is one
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

// The scope file-scope names are declared in: the file's own scope, which sits
// under the scope its pre-parse calls declared into.
void walk_to_file_scope(VirtualMachine *vm) {
    Scope *file =
        vm->compiler.comptime.in_macro_mode ? NULL : vm->compiler.runtime_file_scope;
    while (vm->compiler.scope->next && vm->compiler.scope != file)
        vm->compiler.scope = vm->compiler.scope->next;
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
