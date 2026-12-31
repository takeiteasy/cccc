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

// Top-level declaration driver: function and global-variable declarations,
// goto/label resolution, dead-code marking, and the parse() entry points
// (including the REPL/splice entry points used by comptime).

#include "./parse_internal.h"
#include "ast_walk.h"
#include "vm_runtime.h"

// Whether the newest typedef record for `name` was declared in a system
// header. Only consulted on the conflict path, so the list walk is cheap.
static bool typedef_declared_in_system_header(VirtualMachine *vm, char *name,
                                              int name_len) {
    for (TypeNameRecord *r = vm->compiler.type_names; r; r = r->next)
        if (!r->is_tag && r->name_len == name_len &&
            strncmp(r->name, name, name_len) == 0)
            return r->in_system_header;
    return false;
}

// A same-scope redeclaration must agree with the earlier typedef (C11
// 6.7p3). A clash between two system headers (cccc's bundled header vs the
// SDK's under --use-system-headers) is a warning so the SDK still builds.
static void check_typedef_redefinition(VirtualMachine *vm, Type *ty,
                                       Token *name_tok, char *name) {
    if (vm->compiler.allow_fn_redefinition)
        return;
    VarScope *old = find_var_in_declaring_scope(vm, name, name_tok->len);
    if (!old)
        return;
    bool old_is_typedef = old->type_def != NULL;
    // Two untagged definitions are only compatible across units.
    bool untagged = (ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
                    !type_agg(ty)->struct_tag;
    if (old_is_typedef && is_compatible_qualified_strict(old->type_def, ty) &&
        (!untagged || same_struct(old->type_def, ty)))
        return;
    bool  system = name_tok->file && name_tok->file->is_system_header &&
                   typedef_declared_in_system_header(vm, name, name_tok->len);
    char *fmt    = old_is_typedef
                       ? "typedef redefinition with different types: '%s'"
                       : "'%s' redeclared as a different kind of symbol";
    if (system)
        warn_tok(vm, name_tok, CCCC_WARN_PEDANTIC, fmt, name);
    else
        error_tok(vm, name_tok, fmt, name);
}

// Attributes run once, where the tag or typedef is declared; later uses of the
// shared Type (`struct S g;`, `A g;`) must not run them again.
static void mark_attrs_handled(CustomAttrUse *use) {
    for (; use; use = use->next)
        use->handled = true;
}

static void detach_type_custom_attrs(VirtualMachine *vm, Type *ty) {
    // Element pointers keep theirs, which have run too.
    for (Type *t = ty; type_takes_object_attrs(t); t = t->base)
        mark_attrs_handled(type_attrs(t->base)->custom_attrs);
    if (!type_attrs(ty)->custom_attrs)
        return;
    // A pointer or array keeps what describes it, for passes to read.
    if (type_takes_object_attrs(ty)) {
        mark_attrs_handled(type_attrs(ty)->custom_attrs);
        return;
    }
    type_attrs_mut(vm, ty)->custom_attrs = NULL;
}

// A typedef's aligned(N) sets its alignment outright, lowering it as well as
// raising it; the largest request wins. A member only raises.
static Type *typedef_alignment(VirtualMachine *vm, Token *tok, Type *ty,
                               const VarAttr *attr, int suffix) {
    int align = attr->gnu_align > suffix ? attr->gnu_align : suffix;
    if (!align)
        return ty;
    bool tagged = ty->kind == TY_STRUCT || ty->kind == TY_UNION ||
                  ty->kind == TY_ENUM;
    if (tagged) {
        // The copy is a snapshot; a body that comes later would not reach it.
        bool incomplete = ty->kind == TY_ENUM ? !type_agg(ty)->enum_constants
                                              : ty->size < 0;
        if (incomplete)
            error_tok(vm, tok,
                      "aligned on a typedef of an incomplete type");
        ty = copy_type(vm, ty);
    }
    ty->align      = align;
    ty->decl_align = align;
    ty->align_set  = true;
    return ty;
}

Token *parse_typedef(VirtualMachine *vm, Token *tok, Type *basety,
                     VarAttr *attr, Node **cur) {
    bool first = true;

    while (!consume(vm, &tok, tok, ";")) {
        if (!first)
            tok = skip(vm, tok, ",");
        first    = false;

        DeclName dn;
        Type    *ty = declarator(vm, &tok, tok, basety, &dn);
        if (!dn.tok)
            error_tok(vm, dn.pos, "typedef name omitted");
        warn_unused_packed(vm, dn.own_packed);
        // for a plain typedef of a builtin scalar (`typedef unsigned
        // long DyValue;`), declarator() above returns `basety` itself
        // unmodified (type_suffix() is a no-op with no `[`/`(` following
        // the identifier) -- one of the shared singleton Type objects
        // (ty_ulong, etc.), not a fresh one. Without copying, every
        // subsequent `DyValue`-typed node's ->ty is pointer-identical to
        // every unrelated plain `unsigned long`-typed node's, so a
        // serializer pass matching a typedef alias by Type identity
        // (find_typedef_name_exact, src/core/serialize_type.c) couldn't tell
        // "spell this as DyValue" apart from "this was never typedef'd, spell
        // it as unsigned long" -- and would have to pick one spelling for both,
        // wrongly renaming every plain use of the underlying type. Copying
        // gives each typedef its own Type identity (copy_type sets
        // ->origin, so same_type_or_origin compatibility with the
        // original -- and thus with any other typedef of the same
        // underlying type -- is unaffected); find_typedef()'s lookup
        // (called wherever `DyValue` is used as a type specifier) returns
        // this same copy via sc->type_def below, so every node the
        // typedef's name produces shares its identity, and only those
        // nodes match.
        //
        // Deliberately excluded: TY_STRUCT/TY_UNION/TY_ENUM. Those already
        // have a working, independent alias mechanism in the serializer
        // (find_tag_name takes priority over find_typedef_name, and it
        // matches structurally via same_type_or_origin, not by identity --
        // see serialize_type's TY_STRUCT/TY_UNION/TY_ENUM cases), so they
        // never needed this fix. Copying one would actively break the
        // opaque-handle idiom (`typedef struct Beta Beta;` forward-declared
        // here, its body defined later elsewhere in the same TU): a forward
        // -declared tag is completed by *mutating the same Type object in
        // place* when its body is later parsed (struct_union_decl's
        // `existing` reuse, parse_types.c) -- struct_decl looks the tag up
        // again by name and finds that same live object. copy_type() takes
        // a one-time snapshot; had it fired here, `Beta`'s recorded type
        // would have frozen at its still-incomplete size/members forever,
        // silently reproducing an incomplete `struct Beta` in the output
        // even after the real definition completed the original.
        if (ty->kind != TY_STRUCT && ty->kind != TY_UNION &&
            ty->kind != TY_ENUM)
            ty = copy_type(vm, ty);
        name_pending_struct(vm, ty, dn.tok);
        // Written among the specifiers; the declarator applies its own.
        ty = apply_type_flags(vm, ty, attr);
        CustomAttrUse *own_uses = attr->custom_attrs;
        if (type_takes_object_attrs(ty) && own_uses) {
            ty       = with_custom_attrs(vm, ty, own_uses);
            own_uses = NULL;
        }
        ty = typedef_alignment(vm, dn.tok, ty, attr, dn.align);
        ignore_linkage(vm, ty, attr, dn.tok, "a typedef");
        drop_cleanup_attr(vm, ty, attr, dn.tok);
        if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
            !type_agg(ty)->struct_tag && !type_agg(ty)->typedef_name)
            type_agg_mut(vm, ty)->typedef_name = dn.tok;
        else if (ty->kind == TY_ENUM && !type_agg(ty)->enum_tag &&
                 !type_agg(ty)->typedef_name)
            type_agg_mut(vm, ty)->typedef_name = dn.tok;
        else if (ty->kind != TY_STRUCT && ty->kind != TY_UNION &&
                 ty->kind != TY_ENUM)
            type_agg_mut(vm, ty)->typedef_name = dn.tok;
        char *name = get_ident(vm, dn.tok);
        if (!vm->compiler.current_fn && type_contains_vla(ty))
            error_tok(vm, dn.tok, "variably modified '%s' at file scope", name);
        check_typedef_redefinition(vm, ty, dn.tok, name);
        VarScope *sc       = push_scope(vm, name, dn.tok->len);
        sc->type_def       = ty;
        sc->tok            = dn.tok;
        sc->is_deprecated  = ty->is_deprecated;
        sc->deprecated_msg = type_attrs(ty)->deprecated_msg;
        record_type_name(vm, ty, name, dn.tok->len, false, dn.tok);
        VarAttr uses      = *attr;
        uses.custom_attrs = own_uses;
        run_decl_custom_attrs(vm, ty, &uses, ATTR_TARGET_TYPEDEF, name, ty,
                              NULL, dn.tok);
        // A tag body's attributes (ty == basety) run for each declarator and
        // are detached after the loop.
        if (ty != basety)
            detach_type_custom_attrs(vm, ty);
        // A block-scope typedef of a variably modified type evaluates its
        // lengths here, when the declaration is reached.
        if (cur && type_contains_vla(ty))
            *cur = (*cur)->next = new_unary(
                vm, ND_EXPR_STMT, compute_vla_size(vm, ty, dn.tok), dn.tok);
    }
    detach_type_custom_attrs(vm, basety);
    return tok;
}

// A parameter's pointee lengths (`int (*a)[n]`, `int a[][n]`) were parsed in
// the prototype scope, where the other parameters are placeholders; re-parse
// them in the body scope so they read the real parameters.
static Type *rebind_param_vla(VirtualMachine *vm, Type *ty) {
    if (!ty || !type_contains_vla(ty))
        return ty;
    Type *copy = copy_type(vm, ty);
    copy->base = rebind_param_vla(vm, ty->base);
    if (ty->kind == TY_VLA && !type_arr(ty)->vla_size &&
        type_arr(ty)->vla_len_tok) {
        Token *t                        = type_arr(ty)->vla_len_tok;
        type_arr_mut(vm, copy)->vla_len = conditional(vm, &t, t);
    }
    return copy;
}

// Evaluates each parameter's pointee lengths once, on entry. The size
// temporaries are allocated now (the body's subscripts read them) and the
// statements that fill them are returned for prepending to the body.
Node *param_vla_init_stmts(VirtualMachine *vm, Obj *params) {
    Node  head = {};
    Node *cur  = &head;
    for (Obj *p = params; p; p = p->next) {
        if (!p->is_param || !type_contains_vla(p->ty))
            continue;
        p->vla_extent_impure = type_vla_extent_impure(p->ty);
        p->ty                = rebind_param_vla(vm, p->ty);
        cur = cur->next = new_unary(
            vm, ND_EXPR_STMT, compute_vla_size(vm, p->ty, p->tok), p->tok);
        cur->var = p;
        add_type(vm, cur);
    }
    return head.next;
}

void prepend_stmts(Node *body, Node *stmts) {
    Node *last = stmts;
    if (!last)
        return;
    while (last->next)
        last = last->next;
    last->next = body->body;
    body->body = stmts;
}

// Only a block literal may leave a parameter unnamed.
void create_param_lvars(VirtualMachine *vm, Type *param, bool unnamed) {
    if (param) {
        create_param_lvars(vm, param->next, unnamed);
        if (!param->param_name && unnamed) {
            new_lvar(vm, "", 0, param)->is_param = true;
            return;
        }
        if (!param->param_name)
            error_tok(vm, param->param_name_pos, "parameter name omitted");
        drop_cleanup_attr(vm, param, NULL, param->param_name);
        Obj *var      = new_lvar_at(vm, param->param_name, param);
        var->is_param = true;
        if (param->param_align) {
            var->align     = param->param_align;
            var->align_set = true;
        }
    }
}

// Depth of the innermost cleanup scope that holds both a jump and its label, 0
// for none. The jump leaves the scopes deeper than that, also when it goes to a
// sibling scope of the same depth.
int cleanup_lca_depth(const CleanupChainNode *g, const CleanupChainNode *l) {
    while (g && (!l || g->depth > l->depth))
        g = g->parent;
    while (l && (!g || l->depth > g->depth))
        l = l->parent;
    while (g != l) {
        g = g->parent;
        l = l->parent;
    }
    return g ? g->depth : 0;
}

// Match every ND_GOTO / ND_LABEL_VAL ref in the goto_next-linked range
// [refs, refs_end) against every ND_LABEL in [labels, labels_end), by name.
// Both ranges run newest-first; *_end is exclusive and NULL means "to the end
// of the list". A matched ref gets the label's `unique_label` (copied by
// pointer — the serializer matches unique labels by pointer identity, see
// src/core/serialize_internal.h). Returns true iff every ref in the range
// matched.
//
//   warn_into_cleanup   warn about an ND_GOTO into the scope of a cleanup
//                       variable (meaningful only when the refs and labels
//                       share one parse's cleanup chains)
//   diagnose_undeclared error_tok() on an unmatched ref
//
// This is the shared core of resolve_goto_labels() (whole-function, run once
// after a function body parse) and quote_core()'s hygienic in-template pass.
bool cc_match_goto_labels(VirtualMachine *vm, Node *refs, Node *refs_end,
                          Node *labels, Node *labels_end,
                          bool warn_into_cleanup, bool diagnose_undeclared) {
    bool all_resolved = true;
    for (Node *x = refs; x != refs_end; x = node_ctl(x)->goto_next) {
        if (node_ctl(x)->unique_label) // already bound (e.g. an earlier pass)
            continue;
        for (Node *y = labels; y != labels_end; y = node_ctl(y)->goto_next) {
            if (!node_ctl(x)->label || !node_ctl(y)->label)
                continue;
            if (strlen(node_ctl(x)->label) == strlen(node_ctl(y)->label) &&
                strncmp(node_ctl(x)->label, node_ctl(y)->label,
                        strlen(node_ctl(y)->label)) == 0) {
                node_ctl_mut(vm, x)->unique_label = node_ctl(y)->unique_label;
                // `&&label` also flows through this loop, but enters no scope.
                if (x->kind == ND_GOTO && warn_into_cleanup) {
                    int lca = cleanup_lca_depth(node_ctl(x)->cleanup_chain,
                                                node_ctl(y)->cleanup_chain);
                    // Jumping *into* a cleanup scope (the label sits inside a
                    // cleanup scope the goto is not in) leaves that variable
                    // uninitialized when its cleanup runs at the label's block
                    // exit — ill-formed C.
                    if (node_ctl(y)->cleanup_chain &&
                        node_ctl(y)->cleanup_chain->depth > lca)
                        warn_tok(
                            vm, x->tok, CCCC_WARN_ATTRIBUTES,
                            "goto jumps into scope of variable with "
                            "__attribute__((cleanup)); cleanup may run on an "
                            "uninitialized object");
                }
                y->label_used = true;
                break;
            }
        }

        if (node_ctl(x)->unique_label == NULL) {
            all_resolved = false;
            if (diagnose_undeclared)
                error_tok(vm, x->tok->next, "use of undeclared label");
        }
    }
    return all_resolved;
}

// This function matches gotos or labels-as-values with labels.
//
// We cannot resolve gotos as we parse a function because gotos
// can refer a label that appears later in the function.
// So, we need to do this after we parse the entire function.
//
// a label whose only goto comes from a Quote template is
// not bound until cc_resolve_body_label_refs() runs after macro expansion, so
// when comptime macros exist (`defer_unused`) the "unused label" warning is
// queued for cc_flush_deferred_unused_labels() instead of emitted here.
struct DeferredUnusedLabel {
    Node                       *label;
    struct DeferredUnusedLabel *next;
};

static void resolve_goto_labels(VirtualMachine *vm, bool defer_unused) {
    cc_match_goto_labels(vm, vm->compiler.gotos, NULL, vm->compiler.labels,
                         NULL,
                         /*warn_into_cleanup=*/true,
                         /*diagnose_undeclared=*/true);

    for (Node *label = vm->compiler.labels; label;
         label       = node_ctl(label)->goto_next) {
        if (label->label_used || label->label_maybe_unused)
            continue;
        if (defer_unused) {
            struct DeferredUnusedLabel *d =
                arena_alloc(&vm->compiler.parser_arena,
                            sizeof(struct DeferredUnusedLabel));
            d->label = label;
            d->next  = vm->compiler.deferred_unused_labels;
            vm->compiler.deferred_unused_labels = d;
            continue;
        }
        warn_tok(vm, label->tok, CCCC_WARN_UNUSED, "unused label '%s'",
                 node_ctl(label)->label);
    }

    vm->compiler.gotos = vm->compiler.labels = NULL;
}

void cc_flush_deferred_unused_labels(VirtualMachine *vm) {
    // The list is newest-first; reverse it so warnings come out in source
    // order, as they would have at parse time.
    struct DeferredUnusedLabel *rev = NULL;
    for (struct DeferredUnusedLabel *d = vm->compiler.deferred_unused_labels,
                                    *next;
         d; d = next) {
        next    = d->next;
        d->next = rev;
        rev     = d;
    }
    vm->compiler.deferred_unused_labels = NULL;
    for (struct DeferredUnusedLabel *d = rev; d; d = d->next)
        if (!d->label->label_used)
            warn_tok(vm, d->label->tok, CCCC_WARN_UNUSED, "unused label '%s'",
                     node_ctl(d->label)->label);
}

static Obj *find_func(VirtualMachine *vm, char *name, int name_len) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        VarScope *vs = scope_find_var(sc, name, name_len);
        if (vs)
            return vs->var && vs->var->is_function ? vs->var : NULL;
    }
    return NULL;
}

// A function a declaration names: `visible_ty` is its type in the current
// scope, NULL when only a block-scope declaration whose block has closed
// names it (C17 6.2.2p4: same entity, 6.2.7p2: types must still be compatible).
typedef struct {
    Obj  *fn;
    Type *visible_ty;
} FnDecl;

static FnDecl find_fn_decl(VirtualMachine *vm, char *name, int name_len,
                           bool current_scope_only, Token *tok) {
    FnDecl    d  = {0};
    VarScope *vs = NULL;
    if (current_scope_only) {
        vs = find_var_in_current_scope(vm, name, name_len);
    } else {
        for (Scope *sc = vm->compiler.scope; sc && !vs; sc = sc->next) {
            vs = scope_find_var(sc, name, name_len);
            // The comptime program declares its own copy of a runtime
            // function, never the runtime Obj.
            if (vm->compiler.comptime.in_macro_mode &&
                sc == vm->compiler.comptime.macro_file_scope)
                break;
        }
    }
    if (vs) {
        if (vs->var && vs->var->is_function) {
            d.fn         = vs->var;
            d.visible_ty = vs->fn_ty ? vs->fn_ty : vs->var->ty;
        }
        return d;
    }
    if (current_scope_only)
        return d;
    Obj *hidden = hashmap_get(&vm->compiler.global_decl_map, name);
    if (hidden && !hidden->is_function)
        error_tok(vm, tok, "redeclared as a different kind of symbol");
    d.fn = hidden;
    return d;
}

// __attribute__((sentinel)) / [[gnu::sentinel]] only makes sense on a
// variadic function -- warn (under -Wattributes, matching GCC) when it's
// applied to one that isn't, instead of silently relying on
// validate_sentinel_call()'s per-call-site bounds guard to notice.
static void check_sentinel_variadic(VirtualMachine *vm, Type *ty, Token *name) {
    if (ty && ty->kind == TY_FUNC && ty->is_sentinel && !ty->is_variadic &&
        (vm->compiler.warnings & CCCC_WARN_ATTRIBUTES))
        warn_tok(vm, name, CCCC_WARN_ATTRIBUTES,
                 "sentinel attribute only applies to variadic functions");
}

// The synthesized builtin prototypes (declare_builtin_functions) are in scope
// but not on the globals list. The first user declaration or address-of links
// the Obj in, keeping its identity, so later passes (static-initialiser
// relocations, the serializer) see it.
void link_hidden_builtin(VirtualMachine *vm, Obj *fn) {
    if (!fn || !fn->is_hidden_builtin)
        return;
    fn->is_hidden_builtin = false;
    fn->next              = vm->compiler.globals;
    vm->compiler.globals  = fn;
}

static bool adopt_hidden_builtin(VirtualMachine *vm, Obj *fn, Type *ty,
                                 Token *name, VarAttr *attr) {
    if (!fn || !fn->is_hidden_builtin)
        return false;
    link_hidden_builtin(vm, fn);
    fn->tok          = name;
    fn->display_name = fn->name;
    fn->is_static    = attr->is_static || (attr->is_inline && !attr->is_extern);
    fn->is_inline    = attr->is_inline;
    obj_set_asm_label(vm, fn, type_attrs(ty)->asm_label);
    return true;
}

// Folds a redeclaration's attributes into the type already on `fn`. A prototype
// following an unprototyped `()` declaration then becomes the function's type
// (C17 6.2.7p3 composite), keeping the attributes the `()` declaration carried.
static void merge_fn_type_attrs(VirtualMachine *vm, Type *dst, Type *src) {
    if (type_attrs(src)->format_style) {
        type_attrs_mut(vm, dst)->format_style = type_attrs(src)->format_style;
        type_attrs_mut(vm, dst)->format_string_index =
            type_attrs(src)->format_string_index;
        type_attrs_mut(vm, dst)->format_fmt_first_arg =
            type_attrs(src)->format_fmt_first_arg;
    }
    if (src->nonnull_all)
        dst->nonnull_all = true;
    type_attrs_mut(vm, dst)->nonnull_mask |= type_attrs(src)->nonnull_mask;
    if (src->returns_nonnull)
        dst->returns_nonnull = true;
    if (src->is_sentinel) {
        dst->is_sentinel                      = true;
        type_attrs_mut(vm, dst)->sentinel_pos = type_attrs(src)->sentinel_pos;
    }
    if (type_attrs(src)->alloc_size_idx) {
        type_attrs_mut(vm, dst)->alloc_size_idx =
            type_attrs(src)->alloc_size_idx;
        type_attrs_mut(vm, dst)->alloc_size_idx2 =
            type_attrs(src)->alloc_size_idx2;
    }
    dst->is_malloc |= src->is_malloc;
    if (type_attrs(src)->deallocs)
        type_attrs_mut(vm, dst)->deallocs = merge_deallocs(
            vm, type_attrs(dst)->deallocs, type_attrs(src)->deallocs);
}

static Type *link_type(Obj *fn) {
    return obj_fn(fn)->link_ty ? obj_fn(fn)->link_ty : fn->ty;
}

static Type *fn_composite(VirtualMachine *vm, Type *prior, Type *ty) {
    merge_fn_type_attrs(vm, prior, ty);
    if (prior->is_unprototyped && !ty->is_unprototyped) {
        merge_fn_type_attrs(vm, ty, prior);
        return ty;
    }
    return prior;
}

static void check_fn_redecl(VirtualMachine *vm, Obj *fn, Type *old_ty,
                            bool old_def, Type *ty, Token *name, bool new_def) {
    // The respelled prototype of a generated function drops qualifiers.
    bool synthesized =
        name && name->file && !strcmp(name->file->name, "<inline-macro-fwd>");
    if (synthesized || !old_ty || old_ty->kind != TY_FUNC ||
        is_error_type(old_ty))
        return;
    if (is_compatible_fn_redecl(old_ty, old_def, ty, new_def)) {
        int n = new_def ? knr_unpromoted_param(old_ty, ty) : 0;
        if (n)
            warn_tok(vm, name, CCCC_WARN_OLD_STYLE_DEFINITION,
                     "the promoted type of parameter %d of '%s' does not match "
                     "its prototype",
                     n, obj_display_name(fn));
        return;
    }
    error_tok(vm, name, "conflicting types for '%s'", obj_display_name(fn));
}

// Folds redeclaration `ty` into `fn`. A file-scope declaration sets the type
// calls see; a block-scope one (`scoped`) gives only its own block that type,
// and leaves `fn->ty` for the rest of the file (C17 6.2.7p3). The link type
// keeps the composite of all of them for later compatibility checks.
static void merge_redeclared_fn_type(VirtualMachine *vm, Obj *fn, Type *visible,
                                     Type *ty, bool scoped, char *name,
                                     int name_len) {
    if (!fn->ty)
        return;
    Type *link     = link_type(fn);
    Type *new_link = fn_composite(vm, link, ty);
    Type *new_vis  = ty;
    if (visible)
        new_vis = fn_composite(vm, visible, ty);
    else
        merge_fn_type_attrs(vm, ty, link);

    if (!visible || (scoped && new_vis != visible)) {
        VarScope *sc = push_scope(vm, name, name_len);
        sc->var      = fn;
        if (scoped)
            sc->fn_ty = new_vis;
    }
    if (!scoped)
        fn->ty = new_vis;
    if (new_link != fn->ty || obj_fn(fn)->link_ty)
        obj_fn_mut(vm, fn)->link_ty = new_link == fn->ty ? NULL : new_link;
}

// The prototype or declaration synthesized for a static object this input's
// call generated names that object itself: a static is not found by name once
// another input generated one too.
static Obj *generated_static_for_decl(VirtualMachine *vm, const Token *name,
                                      bool        is_function,
                                      const char *synth_file) {
    if (!name->file || strcmp(name->file->name, synth_file))
        return NULL;
    for (Obj *o = vm->compiler.comptime.macro_globals; o; o = o->next)
        if (o->is_static && o->is_function == is_function &&
            obj_fn(o)->gen_input == vm->compiler.comptime.cur_input &&
            strlen(o->name) == (size_t)name->len &&
            !strncmp(o->name, name->loc, (size_t)name->len))
            return o;
    return NULL;
}

// Pre-parse comptime code that named a static or constexpr global holds its
// Obj, so the definition is built in that one.
static Obj *new_file_gvar(VirtualMachine *vm, Token *name, Type *ty) {
    Obj *var = new_gvar_at(vm, name, ty);
    if (!vm->compiler.runtime_forwards)
        return var;
    for (Obj **p = &vm->compiler.comptime.macro_globals; *p; p = &(*p)->next) {
        Obj *fwd = *p;
        if (!fwd->is_runtime_forward ||
            obj_fn(fwd)->gen_input != vm->compiler.comptime.cur_input ||
            strcmp(fwd->name, var->name))
            continue;
        *p        = fwd->next;
        bool used = fwd->is_used;
        obj_assign(vm, fwd, var);
        fwd->is_used             |= used;
        vm->compiler.globals      = fwd;
        find_var(vm, name)->var   = fwd;
        vm->compiler.runtime_forwards--;
        return fwd;
    }
    return var;
}

// As in gcc, `aligned` on any declaration only raises a function's alignment.
static void merge_fn_align(VirtualMachine *vm, Obj *fn, Token *name, Type *ty,
                           VarAttr *attr) {
    int align = explicit_decl_align(vm, name, ty, attr);
    if (align > fn->align)
        fn->align = align;
}

static bool has_linkage(const Obj *var) {
    return !var->is_local && !var->is_local_symbol && !var->is_nested;
}

// The object or function with linkage that `name` refers to, even where a local
// hides it.
static Obj *find_linked(VirtualMachine *vm, Token *name) {
    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        VarScope *vs = scope_find_var(sc, name->loc, name->len);
        if (vs && vs->var && !vs->var->is_hidden_builtin &&
            has_linkage(vs->var))
            return vs->var;
    }
    return hashmap_get2(&vm->compiler.global_decl_map, name->loc, name->len);
}

// C17 6.7p3: a scope gives a name one meaning, and repeats a declaration only
// of something with linkage. REPL and reload sessions may redo a file-scope
// one. Typedefs and enumerators are checked where they are declared.
void check_redeclaration(VirtualMachine *vm, Token *name, DeclKind kind) {
    if (vm->compiler.allow_fn_redefinition && !vm->compiler.current_fn)
        return;
    bool is_fn = kind == DECL_FUNCTION || kind == DECL_NESTED_FUNCTION;
    const char *fmt = NULL;
    VarScope   *old =
        find_var_in_declaring_scope(vm, name->loc, name->len);
    if (old && old->var && old->var->is_hidden_builtin)
        old = NULL;
    if (old) {
        if (!old->var || old->var->is_function != is_fn)
            fmt = "'%.*s' redeclared as a different kind of symbol";
        else if (kind == DECL_OBJECT)
            fmt = has_linkage(old->var)
                      ? "declaration of '%.*s' with no linkage follows extern "
                        "declaration"
                      : "redefinition of '%.*s'";
        else if (!is_fn && !has_linkage(old->var))
            fmt = "extern declaration of '%.*s' follows declaration with no "
                  "linkage";
    }
    if (!fmt && (kind == DECL_FUNCTION || kind == DECL_EXTERN_OBJECT)) {
        Obj *linked = find_linked(vm, name);
        if (linked && linked->is_function != is_fn)
            fmt = "'%.*s' redeclared as a different kind of symbol";
    }
    if (fmt)
        error_tok(vm, name, (char *)fmt, (int)name->len, name->loc);
}

// A function cannot be `register` or `_Thread_local`, and a block-scope
// declaration of one has external linkage, so not `static`.
static void check_fn_storage_class(VirtualMachine *vm, VarAttr *attr,
                                   Token *name, bool defines_body) {
    refuse_alignas(vm, attr, "a function");
    if (attr->is_register || attr->is_tls ||
        (vm->compiler.current_fn && attr->is_static && !defines_body))
        error_tok(vm, name, "invalid storage class for function '%.*s'",
                  (int)name->len, name->loc);
}

// `auto` declares a function of the enclosing one ahead of its definition.
static bool is_nested_fn_decl(VirtualMachine *vm, const VarAttr *attr) {
    return vm->compiler.current_fn && attr->auto_tok && !attr->is_auto;
}

static void set_nested_fn(VirtualMachine *vm, Obj *fn, Obj *parent, int depth) {
    fn->is_nested                     = true;
    obj_fn_mut(vm, fn)->parent_fn     = parent;
    obj_fn_mut(vm, fn)->nesting_depth = depth;
    // Not visible outside, unless an asm("symbol") label is present.
    if (!obj_attr(fn)->asm_label)
        fn->is_static = true;
}

static void check_nested_fn_decl(VirtualMachine *vm, Obj *fn, Token *name) {
    if (fn && !fn->is_nested)
        error_tok(vm, name,
                  "nested declaration of '%s' follows a declaration that is "
                  "not nested",
                  obj_display_name(fn));
}

void declare_function_prototype(VirtualMachine *vm, Type *ty, DeclName dn,
                                VarAttr *attr, Token *tok) {
    if (attr->operators)
        error_tok(vm, attr->operators->tok,
                  "[[cccc::operator]] binds one function; declare it alone");
    if (attr->is_constexpr)
        error_tok(vm, dn.tok,
                  "constexpr is only supported for object definitions");
    check_fn_storage_class(vm, attr, dn.tok, false);
    bool nested_decl = is_nested_fn_decl(vm, attr);
    check_redeclaration(vm, dn.tok,
                        nested_decl ? DECL_NESTED_FUNCTION : DECL_FUNCTION);
    if (attr->for_init && vm->compiler.c_std < CCCC_STD_C23)
        warn_tok(vm, attr->for_init, CCCC_WARN_PEDANTIC,
                 "declaration of non-variable '%.*s' in 'for' loop initial "
                 "declaration",
                 (int)dn.tok->len, dn.tok->loc);
    ty = apply_var_attrs_to_type(vm, ty, attr);

    char *name_str = get_ident(vm, dn.tok);
    check_sentinel_variadic(vm, ty, dn.tok);

    if (attr->is_noreturn && ty->kind == TY_FUNC)
        ty->is_noreturn = true;

    bool   scoped = vm->compiler.current_fn != NULL && !nested_decl;
    FnDecl found = find_fn_decl(vm, name_str, dn.tok->len,
                                attr->is_static || nested_decl, tok);
    Obj *fn      = found.fn;
    if (nested_decl)
        check_nested_fn_decl(vm, fn, dn.tok);
    bool adopted = adopt_hidden_builtin(vm, fn, ty, dn.tok, attr);
    if (fn) {
        if (!fn->is_function)
            error_tok(vm, tok, "redeclared as a different kind of symbol");
        if (!fn->is_implicit && !adopted)
            check_fn_redecl(vm, fn, link_type(fn), fn->is_definition, ty,
                            dn.tok, false);
        if (fn->is_implicit) {
            fn->ty          = ty;
            fn->is_implicit = false;
            found.visible_ty = ty;
            if (obj_fn(fn)->link_ty)
                obj_fn_mut(vm, fn)->link_ty = NULL;
        }
        if (!fn->is_static && attr->is_static)
            error_tok(vm, dn.tok,
                      "static declaration of '%s' follows non-static "
                      "declaration",
                      fn->name);
        if (!adopted && !fn->is_implicit && !fn->is_definition &&
            found.visible_ty &&
            (vm->compiler.warnings & CCCC_WARN_REDUNDANT_DECLS))
            warn_tok(vm, dn.tok, CCCC_WARN_REDUNDANT_DECLS,
                     "redundant redeclaration of '%s'", fn->name);
        fn->is_maybe_unused |= ty->is_maybe_unused;
        fn->is_deprecated   |= ty->is_deprecated;
        fn->is_noreturn     |= ty->is_noreturn;
        fn->is_pure         |= ty->is_pure;
        fn->is_func_const   |= ty->is_func_const;
        if (type_attrs(ty)->asm_label)
            obj_set_asm_label(vm, fn, type_attrs(ty)->asm_label);
        obj_take_linkage(vm, fn, ty);
        if (type_attrs(ty)->deprecated_msg)
            obj_set_deprecated_msg(vm, fn, type_attrs(ty)->deprecated_msg);
        merge_redeclared_fn_type(vm, fn, found.visible_ty, ty, scoped, name_str,
                                 dn.tok->len);
    } else if (attr->is_static &&
               (fn = generated_static_for_decl(vm, dn.tok, true,
                                               "<inline-macro-fwd>"))) {
        push_scope(vm, name_str, dn.tok->len)->var = fn;
    } else {
        fn                = new_gvar_at(vm, dn.tok, ty);
        fn->is_function   = true;
        fn->is_definition = false;
        fn->is_static =
            attr->is_static || (attr->is_inline && !attr->is_extern);
        fn->is_inline = attr->is_inline;
        obj_set_asm_label(vm, fn, type_attrs(ty)->asm_label);
        if (scoped)
            hashmap_put(&vm->compiler.global_decl_map, name_str, fn);
    }

    if (nested_decl)
        set_nested_fn(vm, fn, vm->compiler.current_fn,
                      vm->compiler.fn_nesting_depth + 1);

    fn->is_root = !obj_is_inline_only(fn);
    merge_param_names(fn, ty);
    claim_param_attrs(vm, fn, ty);
    merge_fn_align(vm, fn, dn.tok, ty, attr);
    run_fn_custom_attrs(vm, fn, ty, attr, dn.tok);
    region_function(vm, fn, ty, dn.tok);
}

void reject_fn_initializer(VirtualMachine *vm, Type *ty, DeclName dn,
                           Token *tok) {
    if (ty->kind == TY_FUNC && dn.tok && equal(tok, "="))
        error_tok(vm, dn.tok, "function '%.*s' is initialized like a variable",
                  (int)dn.tok->len, dn.tok->loc);
}

static void mark_refs_live(VirtualMachine *vm, Obj *var) {
    for (int i = 0; i < obj_fn(var)->refs.len; i++) {
        Obj *fn = find_func(vm, obj_fn(var)->refs.data[i], strlen(obj_fn(var)->refs.data[i]));
        if (fn)
            cc_mark_live(vm, fn);
    }
}

void cc_mark_live(VirtualMachine *vm, Obj *var) {
    if (!var->is_function || var->is_live)
        return;
    var->is_live = true;
    mark_refs_live(vm, var);
}

static bool is_plain_signed_int(Type *ty) {
    return ty && ty->kind == TY_INT && !ty->base && !ty->is_unsigned;
}

static bool is_char_ptr_ptr(Type *ty) {
    return ty && ty->kind == TY_PTR && ty->base && ty->base->kind == TY_PTR &&
           ty->base->base && ty->base->base->size == 1;
}

static void validate_main_signature(VirtualMachine *vm, Obj *fn) {
    if (!fn || !fn->name || strcmp(fn->name, "main") != 0)
        return;

    bool warn = vm->compiler.warnings & CCCC_WARN_MAIN;

    // Check return type.
    if (warn && fn->ty && fn->ty->return_ty &&
        fn->ty->return_ty->kind != TY_INT)
        warn_tok(vm, fn->tok, CCCC_WARN_MAIN,
                 "return type of 'main' is not 'int'");

    // Count parameters and check types.
    int nparams = 0;
    for (Type *p = fn->ty ? fn->ty->params : NULL; p; p = p->next)
        nparams++;

    if (nparams == 0)
        return; // int main(void) — always fine

    if (warn && nparams != 2 && nparams != 3)
        warn_tok(vm, fn->tok, CCCC_WARN_MAIN,
                 "suspicious number of parameters for 'main': expected 0 or 2");

    Type *first = fn->ty->params;
    if (warn && first && !is_plain_signed_int(first))
        warn_tok(vm, first->param_name_pos ? first->param_name_pos : fn->tok,
                 CCCC_WARN_MAIN, "first parameter of 'main' should be 'int'");

    Type *second = first ? first->next : NULL;
    if (warn && second && !is_char_ptr_ptr(second))
        warn_tok(vm, second->param_name_pos ? second->param_name_pos : fn->tok,
                 CCCC_WARN_MAIN,
                 "second parameter of 'main' should be 'char **'");
}

// The `#pragma GCC optimize` / `target` options in effect at the function's
// name become attributes ahead of its own, which take precedence.
static void apply_gcc_options(VirtualMachine *vm, Obj *fn, Token *name) {
    const PragmaOpt *chain = tok_state(name)->gcc_opts;
    if (!chain)
        return;
    int n = 0;
    for (const PragmaOpt *o = chain; o; o = o->prev)
        n++;
    const PragmaOpt **oldest_first = alloca(n * sizeof *oldest_first);
    int total = n;
    for (const PragmaOpt *o = chain; o; o = o->prev)
        oldest_first[--n] = o;

    char  *optimize = NULL, *target = NULL;
    size_t optimize_len = 0, target_len = 0;
    FILE  *opt_f = open_memstream(&optimize, &optimize_len);
    FILE  *tgt_f = open_memstream(&target, &target_len);
    bool   any_optimize = false, any_target = false;
    for (int i = 0; i < total; i++) {
        const PragmaOpt *o = oldest_first[i];
        if (o->is_target) {
            fprintf(tgt_f, "%s%s", any_target ? "," : "", o->text);
            any_target = true;
        } else {
            fprintf(opt_f, "%s%s", any_optimize ? ", " : "", o->text);
            any_optimize = true;
        }
    }
    fclose(opt_f);
    fclose(tgt_f);

    OpaqueAttr *region = NULL, **tail = &region;
    if (any_optimize) {
        *tail = arena_alloc(&vm->compiler.parser_arena, sizeof **tail);
        (*tail)->text = arena_format(vm, "__CCCC_OPTIMIZE(%s)", optimize);
        tail          = &(*tail)->next;
    }
    if (any_target) {
        *tail = arena_alloc(&vm->compiler.parser_arena, sizeof **tail);
        (*tail)->text =
            arena_format(vm, "__attribute__((target(\"%s\")))", target);
    }
    free(optimize);
    free(target);
    obj_attr_mut(vm, fn)->opaque =
        cc_opaque_merge(vm, region, obj_attr(fn)->opaque);
}

typedef struct {
    VirtualMachine *vm;
    Obj            *fn; // the outermost one
    HashMap         own;
} OwnLocals;

static void check_own_locals(OwnLocals *w, Obj *fn);

static void check_own_local(Node *n, void *walk) {
    OwnLocals *w = walk;
    if (n->kind == ND_BLOCK_LITERAL)
        check_own_locals(w, node_misc(n)->block_fn);
    if (n->kind != ND_VAR || !n->var->is_local ||
        hashmap_get_int(&w->own, (long long)(intptr_t)n->var))
        return;
    hashmap_deinit(&w->own);
    error_tok(w->vm, n->tok,
              "nested function '%s' uses %s%s%s of the function around it, "
              "which is not known here; wrap the call in WithFn(fn) { "
              "FnSetBody(...); }",
              w->fn->name, *n->var->name ? "'" : "a size",
              n->var->name, *n->var->name ? "'" : "");
}

static void add_own_locals(OwnLocals *w, Obj *locals) {
    for (Obj *var = locals; var; var = var->next)
        hashmap_put_int(&w->own, (long long)(intptr_t)var, var);
}

static void check_own_locals(OwnLocals *w, Obj *fn) {
    add_own_locals(w, obj_fn(fn)->locals);
    serialize_ast_walk(obj_fn(fn)->body, check_own_local, w);
    for (Obj *c = obj_fn(fn)->nested_children; c;
         c      = obj_fn(c)->next_nested_sibling)
        check_own_locals(w, c);
}

Token *function(VirtualMachine *vm, Token *tok, Type *basety, VarAttr *attr) {
    if (attr->is_constexpr)
        error_tok(vm, tok,
                  "constexpr is only supported for object definitions");

    DeclName dn;
    Type    *ty = object_declarator(vm, &tok, tok, basety, &dn, NULL);
    ty          = apply_var_attrs_to_type(vm, ty, attr);
    if (!dn.tok)
        error_tok(vm, dn.pos, "function name omitted");
    warn_unused_packed(vm, dn.own_packed);
    if (attr->is_auto)
        check_auto_declarator(vm, attr, ty, dn.tok, false);
    reject_fn_initializer(vm, ty, dn, tok);
    char *name_str = get_ident(vm, dn.tok);

    check_sentinel_variadic(vm, ty, dn.tok);

    // Propagate noreturn from attribute to function type
    if (attr->is_noreturn && ty->kind == TY_FUNC)
        ty->is_noreturn = true;

    // Check if this is a nested function (defined inside another function)
    Obj                 *parent_fn             = vm->compiler.current_fn;
    bool                 is_nested             = (parent_fn != NULL);
    Obj                 *saved_locals          = NULL;
    int                  saved_nesting_depth   = 0;
    struct ObjSizeQuery *saved_objsize_queries = NULL;

    if (is_nested) {
        // Save parent's locals - we're about to start a new locals chain
        saved_locals        = vm->compiler.locals;
        saved_nesting_depth = vm->compiler.fn_nesting_depth;
        // the nested function gets its own pending __builtin_object_size
        // query list; resolve_objsize_queries resets it to NULL when the
        // nested body finishes, so the parent's in-flight queries must be
        // parked here rather than lost.
        saved_objsize_queries        = vm->compiler.objsize_queries;
        vm->compiler.objsize_queries = NULL;
    }

    // a nested function *definition* must never merge with an
    // outer, same-named file-scope function -- C17 6.2.1p4 treats scope and
    // linkage as separate axes, and already established nested
    // functions are implicitly static (invisible outside their own scope).
    // own fix (the `attr->is_static` arm's sibling reasoning)
    // established the opposite requirement for a *bodyless* block-scope
    // declaration: it has external linkage (C17 6.2.2p5) and must still
    // resolve through the whole-chain find_func() to bind to the outer
    // function. `defines_body` distinguishes the two: checked the same way
    // as the existing bodyless early-return below (consume(";")), not
    // equal(tok, "{"), since that would miss a K&R definition
    // lesson, called out in own comment on this same function).
    bool   defines_body = !equal(tok, ";");
    bool   nested_decl  = !defines_body && is_nested_fn_decl(vm, attr);
    bool   scoped       = is_nested && !defines_body && !nested_decl;
    check_fn_storage_class(vm, attr, dn.tok, defines_body);
    check_redeclaration(vm, dn.tok, is_nested && !scoped
                                        ? DECL_NESTED_FUNCTION
                                        : DECL_FUNCTION);
    FnDecl found =
        find_fn_decl(vm, name_str, dn.tok->len,
                     attr->is_static || (is_nested && !scoped), dn.tok);
    Obj *fn           = found.fn;
    if (nested_decl)
        check_nested_fn_decl(vm, fn, dn.tok);
    // A file-scope call's definition is parsed again with the program, which
    // defines the input's own declaration then.
    if (fn && fn->is_input_splice && defines_body &&
        vm->compiler.comptime.in_preparse_calls)
        fn = NULL;
    bool adopted      = adopt_hidden_builtin(vm, fn, ty, dn.tok, attr);
    // Save prototype state before the if/else can mutate fn->is_implicit.
    bool had_prior_decl = (fn != NULL) && !fn->is_implicit && !adopted;
    bool had_full_proto =
        had_prior_decl &&
        (vm->compiler.c_std >= CCCC_STD_C23
             ? !fn->ty->is_variadic // C23: () == (void); non-variadic = full
                                    // proto
             : fn->ty->params != NULL); // pre-C23: need an explicit params list
    Type *knr_old_ty  = NULL;
    bool  knr_old_def = false;
    bool is_reload = fn && fn->is_function && fn->is_definition &&
                     equal(tok, "{") && vm->compiler.allow_fn_redefinition &&
                     !is_nested;
    if (is_reload && cc_defined_in_source(vm, fn))
        error_tok(vm, dn.tok, "redefinition of '%s'", name_str);
    if (is_reload) {
        bool new_static =
            attr->is_static || (attr->is_inline && !attr->is_extern);
        if (!is_compatible_qualified_strict(fn->ty, ty) ||
            fn->ty->is_variadic != ty->is_variadic ||
            fn->is_static != new_static)
            error_tok(vm, dn.tok,
                      "redefinition of '%s' with a different signature",
                      name_str);
        Obj *replaced     = fn;
        fn                = new_gvar_at(vm, dn.tok, ty);
        fn->is_function   = true;
        fn->is_definition = true;
        fn->is_static     = new_static;
        fn->is_inline     = attr->is_inline;
        obj_set_asm_label(vm, fn, type_attrs(ty)->asm_label);
        // A never-compiled predecessor has no entry to redirect.
        if (obj_fn(replaced)->code_addr)
            obj_fn_mut(vm, fn)->reload_of = replaced;
    } else if (fn) {
        // Redeclaration
        if (!fn->is_function)
            error_tok(vm, tok, "redeclared as a different kind of symbol");
        if (!fn->is_implicit && !adopted) {
            // A K&R declaration list has not typed the parameters yet.
            if (!equal(tok, "{") && !equal(tok, ";")) {
                knr_old_ty  = link_type(fn);
                knr_old_def = fn->is_definition;
            } else {
                check_fn_redecl(vm, fn, link_type(fn), fn->is_definition, ty,
                                dn.tok, defines_body);
            }
        }
        if (fn->is_implicit) {
            fn->ty          = ty;
            fn->is_implicit = false;
            found.visible_ty = ty;
            if (obj_fn(fn)->link_ty)
                obj_fn_mut(vm, fn)->link_ty = NULL;
        }
        // GNU lets a non-inline definition replace a gnu_inline one.
        bool replaces_gnu_inline = fn->is_definition && fn->is_gnu_inline &&
                                   defines_body && !attr->is_inline;
        if (fn->is_definition && defines_body && !replaces_gnu_inline)
            error_tok(vm, tok, "redefinition of %s", name_str);
        if (!fn->is_static && attr->is_static && !replaces_gnu_inline)
            error_tok(vm, dn.tok,
                      "static declaration of '%s' follows non-static "
                      "declaration",
                      fn->name);
        if (replaces_gnu_inline) {
            fn->is_static = attr->is_static;
            fn->is_inline = false;
            obj_fn_mut(vm, fn)->refs      = (StringArray){0};
        }
        if (!adopted && !fn->is_implicit && !fn->is_definition &&
            found.visible_ty && !defines_body &&
            (vm->compiler.warnings & CCCC_WARN_REDUNDANT_DECLS))
            warn_tok(vm, dn.tok, CCCC_WARN_REDUNDANT_DECLS,
                     "redundant redeclaration of '%s'", fn->name);
        fn->is_definition    = fn->is_definition || defines_body;
        fn->is_maybe_unused |= ty->is_maybe_unused;
        fn->is_deprecated   |= ty->is_deprecated;
        fn->is_noreturn     |= ty->is_noreturn;
        fn->is_pure         |= ty->is_pure;
        fn->is_func_const   |= ty->is_func_const;
        if (type_attrs(ty)->asm_label)
            obj_set_asm_label(vm, fn, type_attrs(ty)->asm_label);
        obj_take_linkage(vm, fn, ty);
        if (type_attrs(ty)->deprecated_msg)
            obj_set_deprecated_msg(vm, fn, type_attrs(ty)->deprecated_msg);
        merge_redeclared_fn_type(vm, fn, found.visible_ty, ty, scoped, name_str,
                                 dn.tok->len);
    } else if (!defines_body && attr->is_static &&
               (fn = generated_static_for_decl(vm, dn.tok, true,
                                               "<inline-macro-fwd>"))) {
        push_scope(vm, name_str, dn.tok->len)->var = fn;
    } else {
        fn                = new_gvar_at(vm, dn.tok, ty);
        fn->is_function   = true;
        fn->is_definition = defines_body;
        fn->is_static =
            attr->is_static || (attr->is_inline && !attr->is_extern);
        fn->is_inline = attr->is_inline;
        obj_set_asm_label(vm, fn, type_attrs(ty)->asm_label);
        if (scoped)
            hashmap_put(&vm->compiler.global_decl_map, name_str, fn);
    }
    merge_param_names(fn, ty);
    claim_param_attrs(vm, fn, ty);
    merge_fn_align(vm, fn, dn.tok, ty, attr);

    // GNU89 `extern inline`, or C99 with gnu_inline: an inline-only
    // definition, never emitted as an external symbol. Judged per definition,
    // so a later real definition of a name clears it.
    if (defines_body)
        fn->is_gnu_inline = attr->is_inline && attr->is_extern &&
                            (ty->is_gnu_inline || attr->is_gnu_inline ||
                             vm->compiler.c_std < CCCC_STD_C99);

    fn->is_root = !obj_is_inline_only(fn);

    if (fn->ty && dn.tok && dn.tok->file)
        cc_note_builtin_signature(vm, name_str, fn->ty, dn.tok->file->name);

    // Before the body, which may use the operator.
    cc_bind_operators(vm, fn, attr);
    if (!is_nested)
        run_early_fn_attrs(vm, fn, ty, attr, dn.tok);

    if (nested_decl)
        set_nested_fn(vm, fn, parent_fn, vm->compiler.fn_nesting_depth + 1);

    if (consume(vm, &tok, tok, ";")) {
        if (is_nested)
            vm->compiler.objsize_queries = saved_objsize_queries;
        run_fn_custom_attrs(vm, fn, ty, attr, dn.tok);
        check_test_params(vm, fn->name, ty, dn.tok->file, dn.tok);
        region_function(vm, fn, ty, dn.tok);
        return tok;
    }

    obj_attr_mut(vm, fn)->def_ty = ty;

    // nested-function tracking must only apply when a body actually
    // follows (checked above, via the early "no body" return) -- not to a
    // bare block-scope declaration/prototype. A block-scope function
    // declaration with no storage-class specifier has *external* linkage
    // (C17 6.2.2p5); it names the enclosing file-scope function, it does not
    // introduce a nested one. Running this unconditionally on whatever `fn`
    // find_fn_decl() returned above used to
    // retroactively flip an already-defined, already-codegen'd file-scope
    // function to is_nested/is_static merely because the current parse
    // happens to be inside another function's body -- corrupting the ABI of
    // every call site emitted afterward (codegen_expr.c's calling_nested
    // path starts passing a static link the callee's body was never
    // compiled to expect). Recompute is_root after this, since is_static may
    // just have changed.
    if (is_nested) {
        set_nested_fn(vm, fn, parent_fn, vm->compiler.fn_nesting_depth + 1);
        // record the parent's locals snapshot the same way a block
        // literal does (parse_blocks.c) so a block literal defined *inside*
        // this nested function can climb past it to capture a variable
        // owned by one of its own ancestors -- see the matching ancestor
        // walk in block_literal() (parse_blocks.c) that now keys off
        // is_nested rather than is_block.
        obj_blk_mut(vm, fn)->block_outer_locals = saved_locals;
        // register `fn` as one of parent_fn's nested_children
        // compound_stmt() (parse_stmt.c) never appends an AST node for a
        // nested function definition, so this is the only way a block
        // literal's own transitive-capture climb (block_literal(),
        // parse_blocks.c) can reach a variable referenced only inside a
        // nested function defined directly in the block's own body.
        // parent_fn may itself be a block (Obj.is_block) -- that's the
        // exact shape is about.
        obj_fn_mut(vm, fn)->next_nested_sibling    = obj_fn(parent_fn)->nested_children;
        obj_fn_mut(vm, parent_fn)->nested_children = fn;
    } else {
        obj_fn_mut(vm, fn)->parent_fn     = NULL;
        fn->is_nested     = false;
        obj_fn_mut(vm, fn)->nesting_depth = 0;
    }

    fn->is_root = !obj_is_inline_only(fn);

    // -Wmissing-declarations / -Wmissing-prototypes for external function
    // definitions.
    if (!vm->compiler.in_type_lookahead && !fn->is_static && !fn->is_nested) {
        bool is_main =
            fn->name && strlen(fn->name) == 4 && !memcmp(fn->name, "main", 4);
        if (!is_main) {
            if ((vm->compiler.warnings & CCCC_WARN_MISSING_DECLARATIONS) &&
                !had_prior_decl && !fn->is_inline)
                warn_tok(vm, dn.tok, CCCC_WARN_MISSING_DECLARATIONS,
                         "no previous declaration for '%s'", fn->name);
            if ((vm->compiler.warnings & CCCC_WARN_MISSING_PROTOTYPES) &&
                !had_full_proto)
                warn_tok(vm, dn.tok, CCCC_WARN_MISSING_PROTOTYPES,
                         "no previous prototype for '%s'", fn->name);
        }
    }

    vm->compiler.current_fn = fn;
    vm->compiler.locals     = NULL;
    if (is_nested)
        vm->compiler.fn_nesting_depth++;

    enter_scope(vm);
    vm->compiler.scope->holds_params = true;

    // K&R declaration-list: type declarations between ')' and '{' that give
    // explicit types to the parameter names.  Update ty->params *before*
    // create_param_lvars so that stack-slot sizes are derived from the correct
    // types (e.g. a double param must get an 8-byte slot, not a 4-byte int
    // slot).
    if ((vm->compiler.warnings & CCCC_WARN_OLD_STYLE_DEFINITION) &&
        !equal(tok, "{") && tok->kind != TK_EOF && is_typename(vm, tok))
        warn_tok(vm, dn.tok, CCCC_WARN_OLD_STYLE_DEFINITION,
                 "old-style (K&R) function definition");
    bool had_knr_list =
        !equal(tok, "{") && tok->kind != TK_EOF && is_typename(vm, tok);
    int  nparams = 0;
    for (Type *p = ty->params; p; p = p->next)
        nparams++;
    bool *knr_typed = arena_alloc(&vm->compiler.parser_arena, nparams + 1);
    memset(knr_typed, 0, nparams + 1);
    while (!equal(tok, "{") && tok->kind != TK_EOF && is_typename(vm, tok)) {
        VarAttr knr_attr = {};
        Type   *basety   = declspec(vm, &tok, tok, &knr_attr);
        refuse_alignas(vm, &knr_attr, "a parameter");
        for (;;) {
            DeclName knr_dn;
            Type    *decl_ty = declarator(vm, &tok, tok, basety, &knr_dn);
            if (knr_dn.tok) {
                char *pname = knr_dn.tok->loc;
                int   plen  = knr_dn.tok->len;
                int idx = 0;
                for (Type *p = ty->params; p; p = p->next, idx++) {
                    if (p->param_name && p->param_name->len == plen &&
                        !memcmp(p->param_name->loc, pname, plen)) {
                        knr_typed[idx]    = true;
                        Token *saved_name = p->param_name;
                        Token *saved_pos  = p->param_name_pos;
                        Type  *saved_next = p->next;
                        type_assign(vm, p, decl_ty);
                        p->param_name     = saved_name;
                        p->param_name_pos = saved_pos;
                        p->next           = saved_next;
                        p->param_align = knr_attr.gnu_align > knr_dn.align
                                             ? knr_attr.gnu_align
                                             : knr_dn.align;
                        break;
                    }
                }
            }
            if (!consume(vm, &tok, tok, ","))
                break;
        }
        tok = skip(vm, tok, ";");
    }

    if (ty->has_ident_list) {
        int idx = 0;
        for (Type *p = ty->params; p; p = p->next, idx++)
            if (!knr_typed[idx] && p->param_name)
                warn_tok(vm, p->param_name, CCCC_WARN_IMPLICIT_INT,
                         "type of '%.*s' defaults to 'int'",
                         p->param_name->len, p->param_name->loc);
    }

    if (had_knr_list) {
        ty->is_knr_def = true;
        if (knr_old_ty)
            check_fn_redecl(vm, fn, knr_old_ty, knr_old_def, ty, dn.tok, true);
    }

    for (Type *p = ty->params; p; p = p->next)
        if (type_has_unspecified_vla(p))
            error_tok(vm, p->param_name ? p->param_name : fn->tok,
                      "star modifier used outside of function prototype");

    validate_main_signature(vm, fn);
    if (ty->return_ty->kind != TY_VOID && type_is_incomplete(ty->return_ty))
        error_tok(vm, fn->tok, "incomplete return type in function definition");
    for (Type *p = ty->params; p; p = p->next)
        if (type_is_incomplete(p))
            error_tok(vm, p->param_name ? p->param_name : fn->tok,
                      "parameter has incomplete type");
    create_param_lvars(vm, ty->params, false);

    // For nested functions, create a hidden __static_link parameter
    // This holds a pointer to the parent function's stack frame (bp)
    // IMPORTANT: This must be added AFTER create_param_lvars because new_lvar
    // prepends to the locals list. We want __static_link to be at the HEAD of
    // the list (offset -1) to match where ENT3 spills REG_A0.
    if (is_nested) {
        new_lvar(vm, "__static_link", 13, pointer_to(vm, ty_void));
    }

    // Note: Struct/union returns are handled via return_buffer in codegen.c
    // The hidden parameter approach was incomplete (caller never provided it),
    // so it has been removed to fix variadic functions with struct returns.
    // Type *rty = ty->return_ty;
    // if ((rty->kind == TY_STRUCT || rty->kind == TY_UNION) && rty->size > 16)
    //     new_lvar(vm, "", pointer_to(rty));

    obj_fn_mut(vm, fn)->params = vm->compiler.locals;

    if (ty->is_variadic)
        obj_fn_mut(vm, fn)->va_area =
            new_lvar(vm, "__va_area__", 11, array_of(vm, ty_char, 136));
    obj_fn_mut(vm, fn)->alloca_bottom =
        new_lvar(vm, "__alloca_size__", 15, pointer_to(vm, ty_char));
    Node *param_vla_inits = param_vla_init_stmts(vm, obj_fn(fn)->params);

    // for a K&R-form definition, is_definition was set from
    // equal(tok, "{") back at :494/:526 -- before the K&R declaration-list
    // loop above ran, when tok was still sitting on that list's leading
    // type, not "{". Re-set it now that the body is confirmed to be next;
    // the bodyless-declaration early-out above (consume(tok, ";")) means
    // only a real definition ever reaches this point, so this can't
    // wrongly mark a prototype.
    fn->is_definition = true;
    apply_gcc_options(vm, fn, dn.tok);
    if (tok_state(dn.tok)->stdc)
        obj_attr_mut(vm, fn)->stdc = tok_state(dn.tok)->stdc;
    tok               = skip(vm, tok, "{");

    // Reset cleanup-scope ancestry for this function body. The ++/-- pairs in
    // compound_stmt balance to NULL, but reset defensively in case of error
    // recovery in a prior function.
    vm->compiler.cur_cleanup_chain = NULL;

    // [https://www.sigbus.info/n1570#6.4.2.2p1] "__func__" is automatically
    // defined as a local variable containing the current function name.
    // Not available before C99 — omitting it causes a natural undeclared-
    // identifier error if used in C89 mode.
    if (vm->compiler.c_std >= CCCC_STD_C99) {
        char *fname    = obj_display_name(fn);
        Type *elem     = copy_type(vm, ty_char);
        elem->is_const = true;
        Type *ty       = array_of(vm, elem, strlen(fname) + 1);
        push_scope(vm, "__func__", 8)->var = new_string_literal(vm, fname, ty);

        // [GNU] __FUNCTION__ and __PRETTY_FUNCTION__ (the same in C) are
        // yet other names of __func__.
        push_scope(vm, "__FUNCTION__", 12)->var =
            new_string_literal(vm, fname, ty);
        push_scope(vm, "__PRETTY_FUNCTION__", 19)->var =
            new_string_literal(vm, fname, ty);
    }

    Token *close_brace = NULL;

    // Negative test: body is expected to fail compilation with a specific
    // error. Compile in error-collection mode and absorb all errors regardless
    // of match. A nested setjmp catches fatal error_tok() longjmps so they are
    // treated the same as recoverable errors: the function body is
    // entered, any error terminates it, and the error is counted and matched
    // normally.
    check_test_params(vm, fn->name, ty, dn.tok->file, dn.tok);
    resolve_test_returns(vm, fn->name, ty->return_ty);
    TestFnRecord *neg_rec = find_neg_test_record(vm, fn->name);
    if (neg_rec) {
        bool          old_collect = vm->collect_errors;
        int           pre_count   = vm->error_count;
        CompileError *pre_tail    = vm->errors_tail;
        jmp_buf       neg_jmp_buf;
        jmp_buf      *saved_jmp_buf = vm->error_jmp_buf;
        vm->collect_errors          = true;
        vm->error_jmp_buf           = &neg_jmp_buf;

        // Save the opening '{' position so we can skip past the body if a
        // fatal longjmp fires and leaves tok stranded inside it.
        Token *body_start = tok;
        // ...and the parser state an error can leave mid-change.
        Scope *body_scope      = vm->compiler.scope;
        CcParseTransient body_transient = cc_parse_transient_save(vm);

        if (setjmp(neg_jmp_buf) == 0) {
            obj_fn_mut(vm, fn)->body = compound_stmt(vm, &tok, tok, &close_brace);
            // Diagnostics here are rolled back below; nothing to defer.
            resolve_goto_labels(vm, /*defer_unused=*/false);
            cc_check_function_end(vm, fn, close_brace ? close_brace : dn.tok);
            obj_fn_mut(vm, fn)->locals = vm->compiler.locals;
            leave_scope(vm);
            resolve_objsize_queries(vm, obj_fn(fn)->body);
            mark_addr_escapes(obj_fn(fn)->body, fn);
            // check_nonnull_flow runs post-parse now -- see the
            // loop in parse() -- so a forward-referenced callee's summary
            // is available. This negative-test path nulls fn->body below
            // regardless, so the function is simply skipped by that loop.
        } else {
            // Fatal error_tok() fired inside the function body.  The error has
            // already been collected by error_tok(); we just need to clean up
            // scope. Advance tok past the closing '}' of the function body so
            // the outer parse loop doesn't try to re-parse tokens from inside
            // the body. Note: tok = skip(vm, tok, "{") above already consumed
            // the opening '{', so body_start is the first token *inside* the
            // body — start at depth 1.
            vm->compiler.scope             = body_scope;
            cc_parse_transient_restore(vm, &body_transient);
            leave_scope(vm);
            int depth = 1;
            for (Token *t = body_start; t && t->kind != TK_EOF; t = t->next) {
                if (equal(t, "{"))
                    depth++;
                else if (equal(t, "}")) {
                    depth--;
                    if (depth == 0) {
                        tok = t->next;
                        break;
                    }
                }
            }
        }

        vm->error_jmp_buf        = saved_jmp_buf;

        CompileError *new_errors = pre_tail ? pre_tail->next : vm->errors;
        int           err_count  = vm->error_count - pre_count;
        if (err_count == 0) {
            neg_rec->neg_passed = 0;
            strncpy(neg_rec->neg_actual, "no error produced",
                    sizeof(neg_rec->neg_actual) - 1);
        } else {
            neg_rec->neg_passed = -1;
            if (new_errors && new_errors->message)
                strncpy(neg_rec->neg_actual, new_errors->message,
                        sizeof(neg_rec->neg_actual) - 1);
            // First check: if error_count operator is set, apply it
            if (neg_rec->error_count_op != CMP_NONE &&
                !apply_cmp_op_i64(neg_rec->error_count_op, err_count,
                                  neg_rec->expect_errors)) {
                snprintf(neg_rec->neg_actual, sizeof(neg_rec->neg_actual),
                         "expected error_count %s %d, got %d",
                         cmp_op_str(neg_rec->error_count_op),
                         neg_rec->expect_errors, err_count);
            } else if (!neg_rec->error_pat) {
                // expect_compile_error = true and no pattern: any error passes

                neg_rec->neg_passed = 1;
            } else {
                // Second check: error message pattern
                if (neg_rec->error_pat_negate) {
                    // error != "pat": passes if NO error contains the pattern
                    bool matched = false;
                    for (CompileError *e = new_errors; e; e = e->next) {
                        if (e->message &&
                            strstr(e->message, neg_rec->error_pat)) {
                            matched = true;
                            snprintf(neg_rec->neg_actual,
                                     sizeof(neg_rec->neg_actual),
                                     "error unexpectedly matched \"%s\": %s",
                                     neg_rec->error_pat, e->message);
                            break;
                        }
                    }
                    if (!matched)
                        neg_rec->neg_passed = 1;
                } else {
                    for (CompileError *e = new_errors; e; e = e->next) {
                        if (e->message &&
                            strstr(e->message, neg_rec->error_pat)) {
                            neg_rec->neg_passed = 1;
                            strncpy(neg_rec->neg_actual, e->message,
                                    sizeof(neg_rec->neg_actual) - 1);
                            break;
                        }
                    }
                }
            }
        }

        if (pre_tail)
            pre_tail->next = NULL;
        else
            vm->errors = NULL;
        vm->errors_tail    = pre_tail;
        vm->error_count    = pre_count;
        vm->collect_errors = old_collect;

        obj_fn_mut(vm, fn)->body = NULL; // suppress codegen — test result is precomputed
        cc_drop_nested_bodies(vm, fn);
    } else {
        obj_fn_mut(vm, fn)->body = compound_stmt(vm, &tok, tok, &close_brace);
        prepend_stmts(obj_fn(fn)->body, param_vla_inits);
        if (!is_nested) {
            obj_fn_mut(vm, fn)->def_begin = attr->decl_start;
            obj_fn_mut(vm, fn)->def_end   = close_brace;
        }
        resolve_goto_labels(vm, vm->compiler.comptime.macro_fns != NULL);
        cc_check_function_end(vm, fn, close_brace ? close_brace : dn.tok);
        obj_fn_mut(vm, fn)->locals = vm->compiler.locals;
        leave_scope(vm);
        resolve_objsize_queries(vm, obj_fn(fn)->body);
        mark_addr_escapes(obj_fn(fn)->body, fn);
        // mark this nested function's captures on whichever enclosing
        // function(s) they belong to, so later analyses over those functions
        // see a complete picture of which locals a nested function mutates.
        if (is_nested)
            mark_nested_captures(fn, obj_fn(fn)->body);
        // A quote can be parsed without the function it is for, or in another.
        if (vm->compiler.scope->next) {
            OwnLocals own = {vm, fn};
            add_own_locals(&own, saved_locals);
            for (Obj *f = parent_fn; f; f = obj_fn(f)->parent_fn)
                add_own_locals(&own, obj_blk(f)->block_outer_locals);
            check_own_locals(&own, fn);
            hashmap_deinit(&own.own);
        }
        // check_nonnull_flow runs post-parse now -- see the loop
        // in parse() -- so a caller of a later-defined function still sees
        // that callee's may-return-null summary.
    }

    // Restore parent function context if this was a nested function
    if (is_nested) {
        vm->compiler.current_fn       = parent_fn;
        vm->compiler.locals           = saved_locals;
        vm->compiler.fn_nesting_depth = saved_nesting_depth;
        vm->compiler.objsize_queries  = saved_objsize_queries;
    } else {
        // CRITICAL: Reset current_fn to NULL for top-level functions!
        // Otherwise the next top-level function will incorrectly think it's
        // nested.
        vm->compiler.current_fn = NULL;
    }

    run_fn_custom_attrs(vm, fn, ty, attr, dn.tok);
    region_function(vm, fn, ty, dn.tok);

    return tok;
}

// A rolled-back error window leaves `fn`'s nested functions holding error
// nodes; without a body they are not generated.
void cc_drop_nested_bodies(VirtualMachine *vm, Obj *fn) {
    for (Obj *c = obj_fn(fn)->nested_children; c;
         c      = obj_fn(c)->next_nested_sibling) {
        obj_fn_mut(vm, c)->body = NULL;
        cc_drop_nested_bodies(vm, c);
    }
}

// Every declaration of an object must agree on its type (C17 6.7p4). A clash
// in a system header is a warning, as for typedefs, so the SDK still builds.
static void check_object_redecl(VirtualMachine *vm, Obj *prev, Type *ty,
                                Token *name_tok) {
    if (is_error_type(prev->ty) || is_error_type(ty) ||
        is_compatible_qualified_strict(prev->ty, ty))
        return;
    if (name_tok->file && name_tok->file->is_system_header)
        warn_tok(vm, name_tok, CCCC_WARN_PEDANTIC, "conflicting types for '%s'",
                 prev->name);
    else
        error_tok(vm, name_tok, "conflicting types for '%s'", prev->name);
}

// fold a redeclaration of an existing global variable (`prev`) into
// it, rather than creating a second Obj. Every rule below only strengthens
// prev's state -- never clears something a prior declaration established --
// because C allows any order of `extern`/definition/tentative redeclarations
// and each one only adds information. Does not touch prev->init_data/rel or
// is_tentative; the caller runs gvar_initializer (which may write init_data)
// and sets/clears is_tentative itself, since those depend on tok, not on
// this declaration's attr/ty alone. Does not check the redefinition case
// either -- the caller must reject `equal(tok,"=") && prev->init_data`
// before calling this, since by the time this runs prev's fields have
// already started changing.
static void merge_global_decl(VirtualMachine *vm, Obj *prev, Type *ty,
                              VarAttr *attr, Token *name_tok, int suffix_align) {
    if (prev->is_function)
        error_tok(vm, name_tok, "redeclared as a different kind of symbol");
    check_object_redecl(vm, prev, ty, name_tok);
    // C17 6.2.2p7: `extern` takes the earlier linkage, nothing else may differ.
    if (attr->is_static && !prev->is_static)
        error_tok(vm, name_tok,
                  "static declaration of '%s' follows non-static declaration",
                  prev->name);
    if (prev->is_static && !attr->is_static && !attr->is_extern &&
        !attr->is_constexpr)
        error_tok(vm, name_tok,
                  "non-static declaration of '%s' follows static declaration",
                  prev->name);
    // C11 6.7.1p3: every declaration of a thread-local says so.
    if (attr->is_tls != prev->is_tls)
        error_tok(vm, name_tok, "%s declaration of '%s' follows %s declaration",
                  attr->is_tls ? "thread-local" : "non-thread-local",
                  prev->name,
                  attr->is_tls ? "non-thread-local" : "thread-local");
    bool is_def_now = !attr->is_extern;

    if (is_def_now)
        prev->is_definition = true;
    if (attr->is_static)
        prev->is_static = true;

    if (attr->is_constexpr) {
        if (attr->is_extern || attr->is_tls)
            error_tok(
                vm, name_tok,
                "constexpr object must be a definition with internal storage");
        prev->is_constexpr = true;
        prev->is_static    = true;
    }

    // A request sticks: a later declaration without one leaves it alone, and
    // one with a request takes the largest.
    int request = var_align_request(vm, name_tok, ty, attr, suffix_align);
    if (request) {
        if (!prev->align_set || request > prev->align)
            prev->align = request;
        prev->align_set = true;
    } else if (!prev->align_set) {
        int decl_align = effective_decl_align(vm, name_tok, ty, attr);
        if (decl_align > prev->align)
            prev->align = decl_align;
    }

    // Definition wins outright; otherwise an incomplete array type adopts a
    // later declaration's complete size (`extern int a[]; extern int a[5];`)
    // so the data-segment allocation loop (which sizes the slot from
    // var->ty->size) gets the real size instead of the first-seen one.
    if (is_def_now || (prev->ty->kind == TY_ARRAY && prev->ty->size < 0 &&
                       ty->kind == TY_ARRAY && ty->size >= 0))
        prev->ty = merge_decl_type_attrs(vm, ty, prev->ty, "object",
                                         prev->name);
    else
        prev->ty = merge_decl_type_attrs(vm, prev->ty, ty, "object",
                                         prev->name);

    if (type_attrs(ty)->asm_label) {
        if (!obj_attr(prev)->asm_label)
            obj_set_asm_label(vm, prev, type_attrs(ty)->asm_label);
        else if (strcmp(obj_attr(prev)->asm_label, type_attrs(ty)->asm_label) != 0)
            error_tok(vm, name_tok, "conflicting asm label for '%s'",
                      prev->name);
    }

    obj_take_linkage(vm, prev, ty);
    obj_add_linkage(vm, prev, attr->opaque, attr->is_weak, attr->alias_target);
    prev->is_maybe_unused |= ty->is_maybe_unused;
    prev->is_deprecated   |= ty->is_deprecated;
    if (!obj_attr(prev)->deprecated_msg)
        obj_set_deprecated_msg(vm, prev, type_attrs(ty)->deprecated_msg);

    if (is_def_now)
        prev->tok = name_tok;
}

// True if ty is a VLA, or a pointer/array chain that bottoms out at one
// (e.g. `int (*p)[n]` at file scope). C11 6.7.6.2p4/6.9.2p3: an object with
// variably modified type must have block scope and no linkage -- a file-
// scope VLA is a constraint violation, not something CCCC should silently
// accept (it previously did; `sizeof` on such a global then read an
// unresolved/zero vla_size and crashed the compiler, see the test added
// alongside this check).
static bool type_has_vla(Type *ty) {
    if (!ty)
        return false;
    if (ty->kind == TY_VLA)
        return true;
    if (ty->kind == TY_PTR || ty->kind == TY_ARRAY)
        return type_has_vla(ty->base);
    return false;
}

static void run_global_attrs(VirtualMachine *vm, Type *ty, VarAttr *attr,
                             Obj *var, Token *name) {
    VarAttr uses = *attr;
    // Folded into the type already by add_specifier_attrs.
    if (type_takes_object_attrs(ty))
        uses.custom_attrs = NULL;
    run_decl_custom_attrs(vm, ty, &uses, ATTR_TARGET_GLOBAL, var->name, var->ty,
                          var, var->tok);
    cc_region_declaration(vm, ATTR_TARGET_GLOBAL, var->name, var->ty, var, name,
                          NULL, NULL, 0);
}

// Attributes written among the specifiers of a pointer or array declaration
// describe it too, so they join its type, where redeclarations are compared and
// passes read them.
static Type *add_specifier_attrs(VirtualMachine *vm, Type *ty,
                                 const VarAttr *attr) {
    return type_takes_object_attrs(ty)
               ? with_custom_attrs(vm, ty, attr->custom_attrs)
               : ty;
}

Token *global_variable(VirtualMachine *vm, Token *tok, Type *basety,
                       VarAttr *attr) {
    bool  first      = true;
    Type *auto_first = NULL;

    while (!consume(vm, &tok, tok, ";")) {
        bool is_extra_declarator = !first;
        if (!first)
            tok = skip(vm, tok, ",");
        first    = false;

        DeclName dn;
        Type    *ty = object_declarator(vm, &tok, tok, basety, &dn, attr);
        if (!dn.tok)
            error_tok(vm, dn.pos, "variable name omitted");
        warn_unused_packed(vm, dn.own_packed);
        reject_fn_initializer(vm, ty, dn, tok);
        if (ty->kind == TY_FUNC && !attr->is_auto) {
            declare_function_prototype(vm, ty, dn, attr, tok);
            continue;
        }
        check_redeclaration(vm, dn.tok, DECL_EXTERN_OBJECT);

        char *var_name     = get_ident(vm, dn.tok);
        int   var_name_len = (int)dn.tok->len;

        drop_cleanup_attr(vm, ty, attr, dn.tok);

        if (type_has_vla(ty))
            error_tok(vm, dn.tok, "variably modified '%s' at file scope",
                      var_name);

        // C23 auto type inference for global variables
        if (attr->is_auto) {
            if (attr->is_extern)
                error_tok(vm, dn.tok, "cannot use 'auto' with 'extern'");
            int decl_depth = check_auto_declarator(vm, attr, ty, dn.tok,
                                                   is_extra_declarator);
            if (!equal(tok, "="))
                error_tok(vm, dn.tok,
                          attr->is_gnu_auto_type
                              ? "'__auto_type' requires an initialized data "
                                "declaration"
                              : "declaration of variable '%.*s' with deduced "
                                "type 'auto' requires an initializer",
                          (int)dn.tok->len, dn.tok->loc);
            if (equal(tok->next, "{"))
                error_tok(vm, tok->next, "cannot use 'auto' with array in C");

            // Probe: parse the initializer expression to infer the type
            Token *eq_tok    = tok;
            Token *probe_tok = tok->next;
            Node  *probe     = assign(vm, &probe_tok, probe_tok);
            add_type(vm, probe);
            cc_reject_bitfield_operand(
                vm, eq_tok->next, probe,
                attr->is_gnu_auto_type ? "__auto_type" : "auto");
            cc_reject_dependent(vm, probe);
            Type *deduced =
                auto_declared_type(vm, ty, auto_deduced_type(vm, probe->ty));

            if (count_ptr_depth(deduced) != decl_depth) {
                char stars[16] = "";
                for (int i = 0; i < decl_depth && i < 15; i++)
                    stars[i] = '*';
                error_tok(vm, dn.tok,
                          "variable '%.*s' with type 'auto%s%s' has "
                          "incompatible initializer",
                          (int)dn.tok->len, dn.tok->loc,
                          decl_depth > 0 ? " " : "", stars);
            }

            check_auto_same_type(vm, attr, &auto_first, deduced, decl_depth,
                                 dn.tok);

            deduced   = add_specifier_attrs(vm, deduced, attr);
            Obj *prev = hashmap_get(&vm->compiler.global_decl_map, var_name);
            Obj *var;
            if (prev) {
                if (prev->init_data)
                    error_tok(vm, dn.tok, "redefinition of '%s'", var_name);
                merge_global_decl(vm, prev, deduced, attr, dn.tok, dn.align);
                push_scope(vm, var_name, var_name_len)->var = prev;
                var                                         = prev;
            } else {
                var               = new_file_gvar(vm, dn.tok, deduced);
                var->is_static    = attr->is_static;
                var->is_constexpr = attr->is_constexpr;
                if (var->is_constexpr) {
                    if (attr->is_tls)
                        error_tok(vm, dn.tok,
                                  "constexpr object must be a definition with "
                                  "internal storage");
                    var->is_static = true;
                }
                set_var_align(vm, var, dn.tok, deduced, attr, dn.align);
                hashmap_put(&vm->compiler.global_decl_map, var_name, var);
            }
            var->is_definition = true;
            obj_add_linkage(vm, var, attr->opaque, attr->is_weak,
                            attr->alias_target);

            // Re-parse from eq_tok to write init_data correctly
            gvar_initializer(vm, &tok, eq_tok->next, var);
            var->is_tentative = false;

            run_global_attrs(vm, ty, attr, var, dn.tok);
            continue;
        }

        // For extern declarations, check whether a macro-generated global
        // already exists in macro_globals.  If so, register it in
        // global_decl_map (so later declarations in this TU canonicalize
        // onto it via the ordinary path below) and push it into scope
        // directly so code referencing this name uses the same Obj that
        // will have init_data and the correct data-segment offset in
        // codegen. (Global variable references are offset-based, unlike
        // function calls which are patched by name, so both the scope and
        // codegen must agree on the same Obj.)
        bool synth_static =
            attr->is_static &&
            generated_static_for_decl(vm, dn.tok, false, "<inline-macro-gvar>");
        if ((attr->is_extern || synth_static) && vm->compiler.comptime.macro_globals &&
            !hashmap_get(&vm->compiler.global_decl_map, var_name)) {
            // This input's own object, else any input's extern one.
            Obj *mg = NULL;
            for (Obj *o = vm->compiler.comptime.macro_globals; o; o = o->next) {
                if (!o->is_function && (int)strlen(o->name) == var_name_len &&
                    strncmp(o->name, var_name, var_name_len) == 0) {
                    if (obj_fn(o)->gen_input == vm->compiler.comptime.cur_input) {
                        mg = o;
                        break;
                    }
                    if (!mg && !synth_static && !o->is_static)
                        mg = o;
                }
            }
            if (mg) {
                hashmap_put(&vm->compiler.global_decl_map, var_name, mg);
                push_scope(vm, var_name, var_name_len)->var = mg;
                resolve_type_attr_args(vm, ty);
                if (equal(tok, "="))
                    gvar_initializer(vm, &tok, tok->next, mg);
                run_global_attrs(vm, ty, attr, mg, dn.tok);
                continue;
            }
        }

        // -Wredundant-decls must be evaluated against the pre-merge
        // state (find_var, a scope-visibility question, not a linkage
        // question) -- evaluating it after merge_global_decl below would
        // always see is_definition already folded in and never fire.
        VarScope *previous = find_var(vm, dn.tok);
        if (previous && previous->var && !previous->var->is_function &&
            !previous->var->is_definition && attr->is_extern &&
            (vm->compiler.warnings & CCCC_WARN_REDUNDANT_DECLS))
            warn_tok(vm, dn.tok, CCCC_WARN_REDUNDANT_DECLS,
                     "redundant redeclaration of '%s'", var_name);

        // canonicalize by name within this translation unit so every
        // reference (offset-based, not name-patched -- see gen_addr) lands
        // on one Obj. See merge_global_decl() for the field-merge rules.
        ty        = add_specifier_attrs(vm, ty, attr);
        Obj *prev = hashmap_get(&vm->compiler.global_decl_map, var_name);
        Obj *var;
        if (prev) {
            if (equal(tok, "=") && prev->init_data)
                error_tok(vm, dn.tok, "redefinition of '%s'", var_name);
            push_scope(vm, var_name, var_name_len)->var = prev;
            resolve_type_attr_args(vm, ty);
            merge_global_decl(vm, prev, ty, attr, dn.tok, dn.align);
            var = prev;
        } else {
            var                = new_file_gvar(vm, dn.tok, ty);
            var->is_definition = !attr->is_extern;
            var->is_static     = attr->is_static;
            var->is_tls        = attr->is_tls;
            var->is_constexpr  = attr->is_constexpr;
            set_var_align(vm, var, dn.tok, ty, attr, dn.align);

            if (var->is_constexpr) {
                if (attr->is_extern || attr->is_tls)
                    error_tok(vm, dn.tok,
                              "constexpr object must be a definition with "
                              "internal storage");
                var->is_static = true;
            }
            hashmap_put(&vm->compiler.global_decl_map, var_name, var);
            resolve_type_attr_args(vm, var->ty);
        }

        obj_add_linkage(vm, var, attr->opaque, attr->is_weak,
                        attr->alias_target);
        if (equal(tok, "="))
            gvar_initializer(vm, &tok, tok->next, var);
        else if (var->is_constexpr)
            error_tok(vm, dn.tok, "constexpr object requires an initializer");
        else if (!attr->is_extern && !attr->is_tls && !var->init_data)
            var->is_tentative = true;

        if (var->storage_unsized && var->ty->size > 0 &&
            !(var->in_headroom && var->ty->size <= CCCC_UNSIZED_SLOT))
            cc_unsized_error(vm, dn.tok, var);

        run_global_attrs(vm, ty, attr, var, dn.tok);
    }
    return tok;
}

// True for a function declarator with no other in its declaration, which may
// be a definition.
bool is_lone_function(VirtualMachine *vm, Token *tok, Type *basety) {
    if (equal(tok, ";"))
        return false;

    Type dummy                     = {};
    bool saved_lookahead           = vm->compiler.in_type_lookahead;
    vm->compiler.in_type_lookahead = true;
    Type *ty = declarator(vm, &tok, tok,
                          basety ? copy_type(vm, basety) : &dummy, NULL);
    vm->compiler.in_type_lookahead = saved_lookahead;
    return ty->kind == TY_FUNC && !equal(tok, ",");
}

// Remove redundant tentative definitions.
static void scan_globals(VirtualMachine *vm) {
    Obj  head;
    Obj *cur = &head;

    for (Obj *var = vm->compiler.globals; var; var = var->next) {
        if (!var->is_tentative) {
            cur = cur->next = var;
            continue;
        }

        // Find another definition of the same identifier.
        Obj *var2 = vm->compiler.globals;
        for (; var2; var2 = var2->next)
            if (var != var2 && var2->is_definition &&
                strlen(var->name) == strlen(var2->name) &&
                strncmp(var->name, var2->name, strlen(var2->name)) == 0)
                break;

        // If there's another definition, the tentative definition
        // is redundant
        if (!var2)
            cur = cur->next = var;
    }

    cur->next            = NULL;
    vm->compiler.globals = head.next;
}

typedef struct {
    Obj *first;
    bool any_used;
} GlobalNameInfo;

// An unused static is not reported when a same-named declaration of the same
// kind appears earlier in vm->compiler.globals or is itself used.
static void warn_unused_globals(VirtualMachine *vm) {
    int n = 0;
    for (Obj *var = vm->compiler.globals; var; var = var->next)
        n++;
    GlobalNameInfo *infos      = calloc(n, sizeof(GlobalNameInfo));
    HashMap         by_name[2] = {};
    int             used       = 0;
    for (Obj *var = vm->compiler.globals; var; var = var->next) {
        HashMap        *map  = &by_name[var->is_function];
        int             len  = strlen(var->name);
        GlobalNameInfo *info = hashmap_get2(map, var->name, len);
        if (!info) {
            info        = &infos[used++];
            info->first = var;
            hashmap_put2_borrowed(map, var->name, len, info);
        }
        if (var->is_used || var->is_maybe_unused)
            info->any_used = true;
    }

    // An alias uses its target.
    for (Obj *var = vm->compiler.globals; var; var = var->next) {
        const char     *target = obj_attr(var)->alias_target;
        GlobalNameInfo *info =
            target ? hashmap_get2(&by_name[var->is_function], target,
                                  strlen(target))
                   : NULL;
        if (info)
            info->any_used = true;
    }

    for (Obj *var = vm->compiler.globals; var; var = var->next) {
        if (!var->is_static || !var->is_definition || var->is_local_symbol ||
            var->is_macro_generated || !var->tok || var->is_used ||
            var->is_maybe_unused)
            continue;
        GlobalNameInfo *info = hashmap_get2(&by_name[var->is_function],
                                            var->name, strlen(var->name));
        if (info->first != var || info->any_used)
            continue;

        warn_tok(vm, var->tok, CCCC_WARN_UNUSED, "unused %s '%s'",
                 var->is_function ? "function" : "variable",
                 obj_display_name(var));
    }

    hashmap_deinit_borrowed(&by_name[0]);
    hashmap_deinit_borrowed(&by_name[1]);
    free(infos);
}

// X(name, arity, exact, kind): `exact` rows never raise an exception or set
// errno for non-signaling operands, so they fold for any such argument; the
// others fold only when every argument and the result are finite. `kind` is
// 1/2/3 (all floating), I (last argument `int`) or R (returns `int`).
#define LIBM_BUILTINS(X)                                                       \
    X(fabs, 1, true, 1)                                                        \
    X(sqrt, 1, false, 1)                                                       \
    X(floor, 1, true, 1)                                                       \
    X(ceil, 1, true, 1)                                                        \
    X(trunc, 1, true, 1)                                                       \
    X(round, 1, true, 1)                                                       \
    X(copysign, 2, true, 2)                                                    \
    X(fmin, 2, true, 2)                                                        \
    X(fmax, 2, true, 2)                                                        \
    X(fma, 3, false, 3)                                                        \
    X(asin, 1, false, 1)                                                       \
    X(acos, 1, false, 1)                                                       \
    X(atan, 1, false, 1)                                                       \
    X(atan2, 2, false, 2)                                                      \
    X(sin, 1, false, 1)                                                        \
    X(cos, 1, false, 1)                                                        \
    X(tan, 1, false, 1)                                                        \
    X(fmod, 2, false, 2)                                                       \
    X(pow, 2, false, 2)                                                        \
    X(rint, 1, false, 1)                                                       \
    X(ldexp, 2, false, I)                                                      \
    X(ilogb, 1, false, R)

#define LIBM_KIND_1 '1'
#define LIBM_KIND_2 '2'
#define LIBM_KIND_3 '3'
#define LIBM_KIND_I 'I'
#define LIBM_KIND_R 'R'

static const struct {
    const char *base;
    int         arity;
    bool        exact;
    char        kind;
} libm_builtins[] = {
#define X(n, ar, ex, k) {#n, ar, ex, LIBM_KIND_##k},
    LIBM_BUILTINS(X)
#undef X
};
static_assert(sizeof libm_builtins / sizeof *libm_builtins ==
                  CCCC_LIBM_BUILTINS,
              "CCCC_LIBM_BUILTINS out of sync with LIBM_BUILTINS");

enum {
#define X(n, ar, ex, k) LIBM_ROW_##n,
    LIBM_BUILTINS(X)
#undef X
};

int libm_builtin_lookup(const char *name, int len, int *row, int *variant) {
    static const char prefix[] = "__builtin_";
    const int         plen     = sizeof(prefix) - 1;
    if (len <= plen || memcmp(name, prefix, plen))
        return 0;
    name += plen;
    len  -= plen;
    for (int i = 0; i < CCCC_LIBM_BUILTINS; i++) {
        int blen = (int)strlen(libm_builtins[i].base);
        if (len < blen || len > blen + 1 ||
            memcmp(name, libm_builtins[i].base, blen))
            continue;
        int v = len == blen         ? 0
                : name[blen] == 'f' ? 1
                : name[blen] == 'l' ? 2
                                    : -1;
        if (v < 0)
            continue;
        *row     = i;
        *variant = v;
        return libm_builtins[i].arity;
    }
    return 0;
}

#define LIBM_APPLY_1(n)                                                        \
    (v == 0   ? (long double)n(a[0])                                           \
     : v == 1 ? (long double)n##f((float)a[0])                                 \
              : n##l((long double)a[0]))
#define LIBM_APPLY_2(n)                                                        \
    (v == 0   ? (long double)n(a[0], a[1])                                     \
     : v == 1 ? (long double)n##f((float)a[0], (float)a[1])                    \
              : n##l((long double)a[0], (long double)a[1]))
#define LIBM_APPLY_3(n)                                                        \
    (v == 0   ? (long double)n(a[0], a[1], a[2])                               \
     : v == 1 ? (long double)n##f((float)a[0], (float)a[1], (float)a[2])       \
              : n##l((long double)a[0], (long double)a[1], (long double)a[2]))
#define LIBM_APPLY_I(n)                                                        \
    (v == 0   ? (long double)n(a[0], (int)a[1])                                \
     : v == 1 ? (long double)n##f((float)a[0], (int)a[1])                      \
              : n##l((long double)a[0], (int)a[1]))
#define LIBM_APPLY_R(n)                                                        \
    (v == 0   ? (long double)n(a[0])                                           \
     : v == 1 ? (long double)n##f((float)a[0])                                 \
              : (long double)n##l((long double)a[0]))

static bool is_signaling_nan(double x) {
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    return isnan(x) && !(bits & 0x0008000000000000ull);
}

// Folds __builtin_<row>[f|l](a...) on the host. Declines (returns false) when
// folding would hide a run-time errno or FP exception, so the call stays.
bool libm_builtin_fold(int row, int variant, const double *a,
                       long double *out) {
    const int v = variant;
    for (int i = 0; i < libm_builtins[row].arity; i++) {
        if (is_signaling_nan(a[i]) ||
            (!libm_builtins[row].exact && !isfinite(a[i])))
            return false;
    }
    // ilogb returns an exception-raising int for 0/inf/NaN, which a finite
    // result check cannot see.
    if (libm_builtins[row].kind == 'R')
        return false;
    long double r = 0;
    switch (row) {
#define X(n, ar, ex, k)                                                        \
    case LIBM_ROW_##n:                                                         \
        r = LIBM_APPLY_##k(n);                                                 \
        break;
        LIBM_BUILTINS(X)
#undef X
    }
    if (!libm_builtins[row].exact && !isfinite(r))
        return false;
    *out = r;
    return true;
}

static void declare_builtin_functions(VirtualMachine *vm) {
    cc_va_list_type(vm);
    Obj *prior_globals = vm->compiler.globals;
    // __builtin_alloca(size) -> void*, also what VLAs lower to
    Type *ty         = func_type(vm, pointer_to(vm, ty_void));
    ty->params       = copy_type(vm, ty_ulong);
    vm->compiler.builtin_alloca =
        new_private_func_obj(vm, "__builtin_alloca", ty);
    // Mark with a stable flag: codegen identifies VLA-lowered alloca calls by
    // this flag rather than pointer identity, because declare_builtin_functions
    // re-runs on every parse() (incl. the macro-expansion re-parse) and would
    // otherwise leave AST nodes pointing at a stale builtin_alloca Obj.
    vm->compiler.builtin_alloca->is_builtin_alloca = true;

    // strlen(s) -> long  (private stub; not in global scope so it doesn't
    // conflict with user redeclarations like `int strcmp(const char *s)`)
    Type *strlen_ty             = func_type(vm, ty_long);
    strlen_ty->params           = pointer_to(vm, ty_char);
    vm->compiler.builtin_strlen = new_private_func_obj(vm, "strlen", strlen_ty);

    // strcmp(a, b) -> int  (private stub; same rationale as strlen above)
    Type *strcmp_ty             = func_type(vm, ty_int);
    strcmp_ty->params           = pointer_to(vm, ty_char);
    strcmp_ty->params->next     = pointer_to(vm, ty_char);
    vm->compiler.builtin_strcmp = new_private_func_obj(vm, "strcmp", strcmp_ty);

    // Private stubs as well. The signatures mirror include/string.h.
    Type *memset_ty               = func_type(vm, pointer_to(vm, ty_void));
    memset_ty->params             = pointer_to(vm, ty_void);
    memset_ty->params->next       = copy_type(vm, ty_int);
    memset_ty->params->next->next = copy_type(vm, ty_long);
    vm->compiler.builtin_memset = new_private_func_obj(vm, "memset", memset_ty);

    // Each `const void *` param below copies ty_void before marking it
    // const (matching the const_char_p pattern just below, __cccc_pc_to_
    // source's file_param) -- pointer_to()'s ->base is the shared ty_void
    // singleton; setting is_const on it directly would corrupt every
    // plain `void` in the rest of the compile (confirmed: without the
    // copy, `void plain_ctor(void)` reserialized as `const void
    // plain_ctor(void)` under a native build's own ctor/dtor smoke test).
    Type *memcpy_ty         = func_type(vm, pointer_to(vm, ty_void));
    memcpy_ty->params       = pointer_to(vm, ty_void);
    memcpy_ty->params->next = pointer_to(vm, copy_type(vm, ty_void));
    memcpy_ty->params->next->base->is_const = true;
    memcpy_ty->params->next->next           = copy_type(vm, ty_long);
    vm->compiler.builtin_memcpy = new_private_func_obj(vm, "memcpy", memcpy_ty);

    Type *memmove_ty            = func_type(vm, pointer_to(vm, ty_void));
    memmove_ty->params          = pointer_to(vm, ty_void);
    memmove_ty->params->next    = pointer_to(vm, copy_type(vm, ty_void));
    memmove_ty->params->next->base->is_const = true;
    memmove_ty->params->next->next           = copy_type(vm, ty_long);
    vm->compiler.builtin_memmove =
        new_private_func_obj(vm, "memmove", memmove_ty);

    Type *memcmp_ty                   = func_type(vm, ty_int);
    memcmp_ty->params                 = pointer_to(vm, copy_type(vm, ty_void));
    memcmp_ty->params->base->is_const = true;
    memcmp_ty->params->next           = pointer_to(vm, copy_type(vm, ty_void));
    memcmp_ty->params->next->base->is_const = true;
    memcmp_ty->params->next->next           = copy_type(vm, ty_long);
    vm->compiler.builtin_memcmp = new_private_func_obj(vm, "memcmp", memcmp_ty);

    // Nothing declares the libc names in lowered C.
    Obj *stubs[] = {vm->compiler.builtin_strlen,  vm->compiler.builtin_strcmp,
                    vm->compiler.builtin_memset,  vm->compiler.builtin_memcpy,
                    vm->compiler.builtin_memmove, vm->compiler.builtin_memcmp};
    for (size_t i = 0; i < sizeof stubs / sizeof *stubs; i++)
        obj_attr_mut(vm, stubs[i])->builtin_spelling =
            arena_format(vm, "__builtin_%s", stubs[i]->name);

    Type *malloc_ty             = func_type(vm, pointer_to(vm, ty_void));
    malloc_ty->params           = copy_type(vm, ty_long);
    vm->compiler.builtin_malloc = new_private_func_obj(vm, "malloc", malloc_ty);
    obj_attr_mut(vm, vm->compiler.builtin_malloc)->builtin_spelling = "__builtin_malloc";
    Type *bfree_ty                                = func_type(vm, ty_void);
    bfree_ty->params                              = pointer_to(vm, ty_void);
    vm->compiler.builtin_bfree = new_private_func_obj(vm, "free", bfree_ty);
    obj_attr_mut(vm, vm->compiler.builtin_bfree)->builtin_spelling = "__builtin_free";

    // __builtin_fabs/sqrt/... forward to the libm function of the same name
    // (private stub, spelled __builtin_* by the serializer).
    static const char suffix[3] = {'\0', 'f', 'l'};
    Type *const       floats[3] = {ty_double, ty_float, ty_ldouble};
    for (int i = 0; i < CCCC_LIBM_BUILTINS; i++) {
        for (int v = 0; v < 3; v++) {
            const char *base = libm_builtins[i].base;
            const char  kind = libm_builtins[i].kind;
            Type       *fty  = func_type(vm, kind == 'R' ? ty_int : floats[v]);
            Type      **tail = &fty->params;
            for (int a = 0; a < libm_builtins[i].arity; a++) {
                bool is_int = kind == 'I' && a == libm_builtins[i].arity - 1;
                *tail       = copy_type(vm, is_int ? ty_int : floats[v]);
                tail        = &(*tail)->next;
            }
            Obj *stub = new_private_func_obj(
                vm, arena_format(vm, "%s%.*s", base, v ? 1 : 0, &suffix[v]),
                fty);
            obj_attr_mut(vm, stub)->builtin_spelling = arena_format(vm, "__builtin_%s%.*s", base,
                                                  v ? 1 : 0, &suffix[v]);
            vm->compiler.builtin_libm[i][v] = stub;
        }
    }
    for (int v = 0; v < 3; v++) {
        Type *fty                 = func_type(vm, floats[v]);
        fty->params               = pointer_to(vm, copy_type(vm, ty_char));
        fty->params->base->is_const = true;
        Obj *stub                 = new_private_func_obj(
            vm, arena_format(vm, "nan%.*s", v ? 1 : 0, &suffix[v]), fty);
        obj_attr_mut(vm, stub)->builtin_spelling =
            arena_format(vm, "__builtin_nan%.*s", v ? 1 : 0, &suffix[v]);
        vm->compiler.builtin_nan[v] = stub;
    }

    // __cccc_pc_to_name(void *pc) -> const char*
    // Private stub for __builtin_pc_function_name — maps a VM bytecode offset
    // (returned by __builtin_return_address) to the enclosing function name.
    Type *pc_to_name_ty = func_type(vm, pointer_to(vm, copy_type(vm, ty_char)));
    pc_to_name_ty->return_ty->base->is_const = true; // const char *
    pc_to_name_ty->params                    = pointer_to(vm, ty_void);
    vm->compiler.builtin_pc_to_name =
        new_private_func_obj(vm, "__cccc_pc_to_name", pc_to_name_ty);

    // __cccc_pc_to_source(void *pc, const char **file, int *line) -> int
    // Private stub for __builtin_pc_source_location.
    Type *pc_to_src_ty = func_type(vm, ty_int);
    Type *pc_param     = pointer_to(vm, ty_void);
    // const char **:  pointer to (const char *)
    Type *const_char_p           = pointer_to(vm, copy_type(vm, ty_char));
    const_char_p->base->is_const = true;
    Type *file_param             = pointer_to(vm, const_char_p);
    Type *line_param             = pointer_to(vm, ty_int);
    pc_to_src_ty->params         = pc_param;
    pc_param->next               = file_param;
    file_param->next             = line_param;
    vm->compiler.builtin_pc_to_source =
        new_private_func_obj(vm, "__cccc_pc_to_source", pc_to_src_ty);

    // setjmp(jmp_buf) -> int
    // jmp_buf is an array type, but we'll treat it as a pointer for now.
    // The pointee type here (void) is just the VM-side parameter shape;
    // it does not need to (and, under a native build, must not -- see)
    // agree with the real host jmp_buf ABI. serialize_type.c suppresses the
    // implicit cast to `long *` at each of these four call sites and
    // prints `(void *)` instead, so the emitted C never claims the arg is
    // a `long *` there. jmp_buf itself is include/setjmp.h's
    // `long long[40]` -- sized to cover every supported host's real
    // sizeof(jmp_buf) (see that header's comment).
    Type *setjmp_ty             = func_type(vm, ty_int);
    setjmp_ty->params           = pointer_to(vm, ty_void);
    vm->compiler.builtin_setjmp = new_gvar(vm, "setjmp", 6, setjmp_ty);
    vm->compiler.builtin_setjmp->is_definition = false;

    // longjmp(jmp_buf, int) -> void (noreturn)
    // What a jmp_buf decays to, so `void (*)(jmp_buf, int)` accepts it.
    Type *longjmp_ty             = func_type(vm, ty_void);
    longjmp_ty->params           = pointer_to(vm, ty_llong);
    longjmp_ty->params->next     = copy_type(vm, ty_int);
    vm->compiler.builtin_longjmp = new_gvar(vm, "longjmp", 7, longjmp_ty);
    vm->compiler.builtin_longjmp->is_definition = false;

    // _setjmp/_longjmp: POSIX variants without signal-mask save/restore.
    // In the cccc VM there is no signal mask, so these are identical builtins.
    vm->compiler.builtin__setjmp = new_gvar(vm, "_setjmp", 7, setjmp_ty);
    vm->compiler.builtin__setjmp->is_definition = false;
    vm->compiler.builtin__longjmp = new_gvar(vm, "_longjmp", 8, longjmp_ty);
    vm->compiler.builtin__longjmp->is_definition = false;

    Type *const_char             = copy_type(vm, ty_char);
    const_char->is_const         = true;
    Type *dlopen_ty             = func_type(vm, pointer_to(vm, ty_void));
    dlopen_ty->params           = pointer_to(vm, const_char);
    dlopen_ty->params->next     = copy_type(vm, ty_int);
    vm->compiler.builtin_dlopen = new_gvar(vm, "dlopen", 6, dlopen_ty);
    vm->compiler.builtin_dlopen->is_definition = false;

    Type *dlsym_ty             = func_type(vm, pointer_to(vm, ty_void));
    dlsym_ty->params           = pointer_to(vm, ty_void);
    dlsym_ty->params->next     = pointer_to(vm, const_char);
    vm->compiler.builtin_dlsym = new_gvar(vm, "dlsym", 5, dlsym_ty);
    vm->compiler.builtin_dlsym->is_definition = false;

    Type *dlclose_ty                          = func_type(vm, ty_int);
    dlclose_ty->params                        = pointer_to(vm, ty_void);
    vm->compiler.builtin_dlclose = new_gvar(vm, "dlclose", 7, dlclose_ty);
    vm->compiler.builtin_dlclose->is_definition = false;

    Type *dlerror_ty             = func_type(vm, pointer_to(vm, ty_char));
    vm->compiler.builtin_dlerror = new_gvar(vm, "dlerror", 7, dlerror_ty);
    vm->compiler.builtin_dlerror->is_definition = false;

    // signal(int sig, void (*func)(int)) -> void (*)(int)
    Type *signal_handler_ty   = func_type(vm, ty_void);
    signal_handler_ty->params = copy_type(vm, ty_int);
    Type *signal_ty         = func_type(vm, pointer_to(vm, signal_handler_ty));
    signal_ty->params       = copy_type(vm, ty_int);
    signal_ty->params->next = pointer_to(vm, signal_handler_ty);
    vm->compiler.builtin_signal = new_gvar(vm, "signal", 6, signal_ty);
    vm->compiler.builtin_signal->is_definition = false;

    // raise(int sig) -> int
    Type *raise_ty             = func_type(vm, ty_int);
    raise_ty->params           = copy_type(vm, ty_int);
    vm->compiler.builtin_raise = new_gvar(vm, "raise", 5, raise_ty);
    vm->compiler.builtin_raise->is_definition = false;

    // __cccc_block_copy_impl(void *desc) -> void*
    // Internal helper backing the Block_copy() extension; resolved to the
    // host cfunc registered in the FFI table by register_stdlib_functions.
    // Declared as a global prototype so Block_copy's parser lookup finds it.
    Type *block_copy_ty   = func_type(vm, pointer_to(vm, ty_void));
    block_copy_ty->params = pointer_to(vm, ty_void);
    vm->compiler.builtin_block_copy =
        new_gvar(vm, "__cccc_block_copy_impl", 22, block_copy_ty);
    vm->compiler.builtin_block_copy->is_function   = true;
    vm->compiler.builtin_block_copy->is_definition = false;

    // free(void*) -> void
    // Ensures Block_release always resolves even when <stdlib.h> is not
    // included. Named "free" so codegen's is_extern_func_name("free")
    // check routes it to MFRE (CCCC_VM_HEAP) or the host free() via FFI.
    Type *free_ty                            = func_type(vm, ty_void);
    free_ty->params                          = pointer_to(vm, ty_void);
    vm->compiler.builtin_free                = new_gvar(vm, "free", 4, free_ty);
    vm->compiler.builtin_free->is_function   = true;
    vm->compiler.builtin_free->is_definition = false;

    // These stay off the globals list until a user declaration of the name
    // links the Obj back in (adopt_hidden_builtin).
    for (Obj *o = vm->compiler.globals; o && o != prior_globals; o = o->next) {
        o->is_hidden_builtin = true;
        o->is_function       = true;
    }
    vm->compiler.globals = prior_globals;
}

// Parse file-scope declarations (typedef | function-definition |
// global-variable | static_assert) from `tok` until TK_EOF, into whatever
// scope and vm->compiler.globals list the caller has already set up. Does
// NOT enter/leave scope, reset globals, or run any post-parse passes -- it
// is the shared unit of work behind parse()'s top-level loop, REPL top-level
// declarations (cc_parse_repl_unit), and demand-driven comptime declaration
// splicing (splice_comptime_decl).
// A file-scope `asm("...")` is basic asm outside any function; `asm("sym")`
// after a declarator is a label and is handled by the declarator, not here.
static bool is_file_scope_asm(Token *tok) {
    return (equal(tok, "asm") || equal(tok, "__asm") ||
            equal(tok, "__asm__")) &&
           equal(tok->next, "(");
}

// file-scope-asm = ("asm" | "__asm__" | "__asm") "(" string-literal ")" ";"
static Token *file_scope_asm(VirtualMachine *vm, Token *tok) {
    Token *kw = tok;
    tok       = skip(vm, tok->next, "(");
    if (tok->kind != TK_STR || tok_lit(tok)->ty->base->kind != TY_CHAR)
        error_tok(vm, tok, "expected asm string literal, found '%.*s'",
                  tok->len, tok->loc);
    FileAsmRecord *rec = calloc(1, sizeof(FileAsmRecord));
    rec->text          = tok_lit(tok)->str;
    if (vm->compiler.file_asms_tail)
        vm->compiler.file_asms_tail->next = rec;
    else
        vm->compiler.file_asms = rec;
    vm->compiler.file_asms_tail = rec;

    if (vm->compiler.asm_passthru)
        cc_asm_passthru_add_file_asm(vm, rec->text);
    else if (!vm->compiler.serializes_output && !vm->compiler.asm_callback)
        warn_tok(vm, kw, CCCC_WARN_IGNORED_FEATURES,
                 "file-scope asm is not executed by the VM");

    tok = skip(vm, tok->next, ")");
    return skip(vm, tok, ";");
}

static Token *parse_file_scope_decls(VirtualMachine *vm, Token *tok,
                                     bool stop_at_expr);

static char *type_tag_name(VirtualMachine *vm, Type *ty) {
    Token *tag = type_tag_token(ty);
    return tag ? arena_strndup(vm, tag->loc, tag->len) : NULL;
}

static bool is_file_scope_item(VirtualMachine *vm, Token *tok) {
    return equal(tok, ";") || equal(tok, "_Static_assert") ||
           equal(tok, "static_assert") || is_file_scope_asm(tok) ||
           cc_is_operator_bind(tok) ||
           is_decl_start(vm, tok);
}

static Token *parse_file_scope_decls(VirtualMachine *vm, Token *tok,
                                     bool stop_at_expr);

// Declares the functions written in struct bodies, once the declaration holding
// them is complete, so the struct has its name and its size.
static void run_struct_functions(VirtualMachine *vm) {
    Compiler *c = &vm->compiler;
    if (c->comptime.in_macro_mode || c->current_fn)
        return;
    PendingStruct *all = c->pending_structs;
    c->pending_structs = NULL;
    for (PendingStruct *p = all; p; p = p->next) {
        Token *tag         = type_tag_token(p->owner);
        Token *name        = p->typedef_name ? p->typedef_name : tag;
        if (!name)
            error_tok(vm, p->fns->name,
                      "a %s with functions needs a tag or a typedef name",
                      p->owner->kind == TY_UNION ? "union" : "struct");
        cc_struct_function_decls(vm, p, name);
        for (int i = 0; i < 2; i++) {
            // What the library wrote is under the pragmas the struct is under.
            for (Token *t = p->out[i]; t; t = t->next)
                if (!t->state)
                    t->state = p->fns->name->state;
            cc_region_inherit(vm, p->out[i], NULL, p->fns->name);
        }
        note_struct_functions(vm, p);
    }
    // Every function is declared before the first body, which may call it. A
    // struct parsed early, for GetType, leaves the bodies to its declaration.
    for (int i = 0; i < (c->comptime.in_index_splice ? 1 : 2); i++)
        for (PendingStruct *p = all; p; p = p->next)
            if (p->out[i])
                parse_file_scope_decls(vm, p->out[i], false);
}

// `stop_at_expr` returns at the first token that starts no declaration.
static Token *parse_file_scope_decls(VirtualMachine *vm, Token *tok,
                                     bool stop_at_expr) {
    OperatorDef *operator_mark = vm->compiler.operator_attrs;
    while (tok->kind != TK_EOF) {
        cc_check_operator_attrs(vm, operator_mark);
        run_fn_type_attrs(vm);
        run_pending_attrs(vm);
        run_struct_functions(vm);

        if (stop_at_expr && !is_file_scope_item(vm, tok))
            break;

        // _Static_assert or static_assert (C23) - check before declspec
        if (equal(tok, "_Static_assert") || equal(tok, "static_assert")) {
            Token *decl_tok = tok;
            Node  *cond     = NULL;
            char  *msg      = NULL;
            int    msg_len  = 0;
            tok = static_assert_decl(vm, tok, &cond, &msg, &msg_len);
            // file scope leaves no Node to stash onto (unlike the
            // block-scope arm in stmt()), so keep it in its own list on
            // Compiler for serialize_program.c to re-emit -- see
            // StaticAssertRecord's own comment.
            StaticAssertRecord *rec     = calloc(1, sizeof(StaticAssertRecord));
            rec->cond                   = cond;
            rec->msg                    = msg;
            rec->msg_len                = msg_len;
            rec->tok                    = decl_tok;
            rec->next                   = vm->compiler.static_asserts;
            vm->compiler.static_asserts = rec;
            continue;
        }

        if (is_file_scope_asm(tok)) {
            tok = file_scope_asm(vm, tok);
            continue;
        }

        // File-scope macro calls to non-inline macros are executed pre-parse
        // by cc_execute_inline_macros and their tokens are removed. If the
        // parser still sees one, it had arguments or was missed; skip it.
        // File-scope macro calls are executed pre-parse; skip any that remain.
        if (!vm->compiler.comptime.in_macro_mode && tok->kind == TK_IDENT &&
            equal(tok->next, "(")) {
            MacroFn *pm = find_macro_fn(vm, tok);
            if (pm) {
                // Skip the call tokens (was executed pre-parse).
                // Walk to matching ')' respecting nesting.
                tok       = tok->next->next; // after '('
                int depth = 1;
                while (tok && tok->kind != TK_EOF && depth > 0) {
                    if (equal(tok, "("))
                        depth++;
                    else if (equal(tok, ")")) {
                        depth--;
                        if (depth == 0)
                            break;
                    }
                    tok = tok->next;
                }
                tok = skip(vm, tok, ")");
                tok = skip(vm, tok, ";");
                continue;
            }
        }

        if (cc_is_operator_bind(tok)) {
            tok = cc_parse_operator_bind(vm, tok);
            continue;
        }

        cc_apply_region_attrs(vm, tok);
        VarAttr attr   = {};
        attr.decl_start = tok;
        Type   *basety = object_declspec(vm, &tok, tok, &attr);
        if (equal(tok, ";"))
            warn_empty_declaration(vm, attr.decl_start, tok, basety, &attr);

        // Function
        if (!attr.is_typedef && is_lone_function(vm, tok, basety)) {
            tok = function(vm, tok, basety, &attr);
            continue;
        }
        resolve_attr_args(vm, attr.custom_attrs);

        // Typedef
        if (attr.is_typedef) {
            tok = parse_typedef(vm, tok, basety, &attr, NULL);
            continue;
        }

        // File-scope type declaration such as @serialize struct Point { ... };
        if (equal(tok, ";")) {
            if (has_custom_attrs(basety, &attr)) {
                run_decl_custom_attrs(vm, basety, &attr, ATTR_TARGET_TYPE,
                                      type_tag_name(vm, basety), basety, NULL,
                                      type_tag_token(basety));
                if (attr.defines_tag)
                    detach_type_custom_attrs(vm, basety);
            }
            tok = tok->next;
            continue;
        }

        // Attributes written inside `struct S { ... } @attr g;` belong to S.
        if (attr.defines_tag && type_attrs(basety)->custom_attrs) {
            VarAttr none = {};
            run_decl_custom_attrs(vm, basety, &none, ATTR_TARGET_TYPE,
                                  type_tag_name(vm, basety), basety, NULL,
                                  type_tag_token(basety));
            detach_type_custom_attrs(vm, basety);
        }

        // Global variable
        tok = global_variable(vm, tok, basety, &attr);
    }
    cc_check_operator_attrs(vm, operator_mark);
    run_fn_type_attrs(vm);
    run_pending_attrs(vm);
    run_struct_functions(vm);
    return tok;
}

// parse an already-materialized, EOF-terminated file-scope declaration
// (produced by the comptime declaration index's splice path in macros.c)
// into the comptime program's own file scope
// (vm->compiler.comptime.macro_file_scope), regardless of where in the comptime
// parse the miss that triggered this happened.
//
// Contained: a malformed splice (most plausibly an exotic declaration cccc
// can't parse in isolation) degrades to returning false -- an ordinary "not
// found" at the use site -- instead of the longjmp/exit an uncontained
// error_tok()/error_at() would perform out of the whole compile. Not fully
// transactional: a declaration that fails partway through may leave an inert
// (never looked up again) partial Obj in vm->compiler.globals or a partial
// scope registration. Accepted as a bounded, one-shot cost -- the caller marks
// the failing entry CD_FAILED and never retries it -- rather than adding a full
// scope/globals snapshot-restore for what should be a rare path.
bool cc_parse_splice_range(VirtualMachine *vm, Token *tok) {
    Obj     *saved_locals        = vm->compiler.locals;
    Obj     *saved_current_fn    = vm->compiler.current_fn;
    Scope   *saved_scope         = vm->compiler.scope;
    // What the interrupted parse has queued is not this declaration's.
    CcParseTransient saved_transient = cc_parse_transient_reset(vm);
    bool     saved_splice_active = vm->compiler.comptime.comptime_splice_active;
    uint64_t saved_warnings      = vm->compiler.warnings;
    uint64_t saved_werror        = vm->compiler.warning_errors;
    bool     saved_quiet         = vm->compiler.comptime.quiet_splice;
    int      saved_error_count   = vm->error_count;
    jmp_buf *saved_jmp           = vm->error_jmp_buf;
    jmp_buf  local;

    vm->compiler.locals     = NULL;
    vm->compiler.current_fn = NULL;
    if (vm->compiler.comptime.in_preparse_calls && !vm->compiler.comptime.in_macro_mode &&
        vm->compiler.runtime_file_scope)
        vm->compiler.scope = vm->compiler.runtime_file_scope;
    else if (vm->compiler.comptime.macro_file_scope)
        vm->compiler.scope = vm->compiler.comptime.macro_file_scope;
    // a splice can be triggered two ways -- during the comptime
    // *parse* (is_typename/find_tag/primary()'s hooks, in_macro_mode
    // already true) or during comptime *execution*, well after
    // compile_macro_program reset in_macro_mode to false (reflection.c's
    // GetType()/VarRef()/FindGlobal(), via cc_comptime_resolve_type_name/
    // _value_name). Either way, the declaration being spliced in here must
    // itself parse AS IF still inside the comptime parse -- e.g. a struct
    // member naming another not-yet-spliced tag needs find_tag()'s own hook
    // to fire recursively. comptime_splice_active (not in_macro_mode itself
    // -- see its declaration, vm.h) is what those hooks check.
    vm->compiler.comptime.comptime_splice_active = true;
    // Suppress warnings for the duration -- a spliced header declaration
    // (e.g. -Wredundant-decls on a struct also visible via a shared block) is
    // not something the user can act on from here.
    vm->compiler.warnings              = 0;
    vm->compiler.warning_errors        = 0;
    vm->compiler.comptime.quiet_splice = true;
    vm->error_jmp_buf                  = &local;

    bool ok;
    if (setjmp(local) == 0) {
        parse_file_scope_decls(vm, tok, false);
        ok = (vm->error_count == saved_error_count);
    } else {
        ok = false;
    }

    cc_parse_transient_restore(vm, &saved_transient);
    vm->error_jmp_buf                   = saved_jmp;
    vm->compiler.warnings               = saved_warnings;
    vm->compiler.warning_errors         = saved_werror;
    vm->compiler.comptime.quiet_splice  = saved_quiet;
    vm->compiler.comptime.comptime_splice_active = saved_splice_active;
    vm->compiler.scope                  = saved_scope;
    vm->compiler.current_fn             = saved_current_fn;
    vm->compiler.locals                 = saved_locals;
    return ok;
}

// Backtick text is rewritten before the parse; any left over is unusable.
static void reject_raw_text(VirtualMachine *vm, Token *tok) {
    for (; tok && tok->kind != TK_EOF; tok = tok->next) {
        if (tok->kind == TK_PRAGMA)
            error_tok(vm, tok, "'#pragma %s' was not expanded",
                      tok_lit(tok)->pragma->reg->name);
        if (tok->kind != TK_RAW)
            continue;
        int name_len = tok_lit(tok)->name_len;
        if (name_len)
            error_tok(vm, tok, "reader '%.*s' is not defined", name_len,
                      tok->loc);
        error_tok(vm, tok, "token quote outside a comptime function");
    }
}

// program = (typedef | function-definition | global-variable)*
Obj *parse(VirtualMachine *vm, Token *tok) {
    // Initialize error recovery placeholder
    vm->compiler.error_var.name = "<error>";
    vm->compiler.error_var.ty   = ty_error;

    // The file-scope calls that ran before this parse declared their names in
    // a scope of their own; the file scope sits under it.
    PreparseSeed *seed =
        vm->compiler.comptime.in_macro_mode ? NULL : vm->compiler.comptime.parse_seed;
    if (seed && seed->scope)
        vm->compiler.scope = seed->scope;

    // Initialize global scope
    enter_scope(vm);

    // remember the comptime program's own file scope so a
    // demand-driven splice (splice_comptime_decl, below) can land its
    // declaration there even when the miss that triggered it happened deep
    // inside a comptime function body's block scope.
    if (vm->compiler.comptime.in_macro_mode)
        vm->compiler.comptime.macro_file_scope = vm->compiler.scope;
    else
        vm->compiler.runtime_file_scope = vm->compiler.scope;

    reject_raw_text(vm, tok);
    mark_struct_function_files(vm, tok);
    cc_mark_keyed_arg_files(vm, tok);
    cc_mark_construction_files(vm, tok);
    cc_mark_operator_files(vm, tok);
    declare_builtin_functions(vm);
    vm->compiler.globals = NULL;
    // reset the per-TU global-declaration canonicalization map. Must
    // happen here, not just once at vm init, because main.c reuses one vm
    // across multiple input files (parse() runs once per TU) -- a stale
    // entry from a previous TU would otherwise alias an unrelated Obj by
    // name across TUs, which is exactly the cross-module hazard
    // cc_link_progs (not this map) is responsible for.
    hashmap_deinit(&vm->compiler.global_decl_map);
    memset(&vm->compiler.global_decl_map, 0,
           sizeof(vm->compiler.global_decl_map));
    vm->compiler.comptime.parse_seed = NULL;

    bool saved_liveness         = vm->compiler.liveness_known;
    vm->compiler.liveness_known = false;
    tok = parse_file_scope_decls(vm, tok, false);

    // An internal Obj left without its definition would link as an extern.
    if (vm->compiler.runtime_forwards && !vm->compiler.comptime.in_macro_mode &&
        !vm->error_count)
        for (Obj *o = vm->compiler.comptime.macro_globals; o; o = o->next)
            if (o->is_runtime_forward &&
                obj_fn(o)->gen_input == vm->compiler.comptime.cur_input)
                error_tok(vm, o->tok, "'%s' is never defined", o->name);

    for (Obj *var = vm->compiler.globals; var; var = var->next)
        if (var->is_live) // before its references were known
            mark_refs_live(vm, var);
        else if (var->is_root ||
                 (var->is_function && obj_fn(var)->body && !obj_is_inline_only(var)))
            cc_mark_live(vm, var);
    vm->compiler.liveness_known =
        !vm->compiler.comptime.in_macro_mode || saved_liveness;

    // Remove redundant tentative definitions.
    scan_globals(vm);
    // A later REPL unit may still complete the type.
    if (!vm->compiler.allow_fn_redefinition)
        for (Obj *var = vm->compiler.globals; var; var = var->next) {
            if (var->is_function || !var->is_definition)
                continue;
            if ((var->ty->kind == TY_STRUCT || var->ty->kind == TY_UNION) &&
                var->ty->size < 0)
                error_tok(vm, var->tok, "'%s' has a type that is never completed",
                          var->name);
            if (var->is_tentative && var->ty->kind == TY_ARRAY &&
                var->ty->array_len < 0) {
                warn_tok(vm, var->tok, CCCC_WARN_TENTATIVE_DEFINITION_ARRAY,
                         "array '%s' assumed to have one element", var->name);
                var->ty = array_completed(vm, var->ty, 1);
            }
        }
    warn_unused_globals(vm);

    // run the flow-sensitive -Wnonnull/-Wmaybe-nonnull pass here,
    // post-parse over every function, rather than inline as each
    // definition finishes (the old scheme). This is what lets a
    // caller see the may-return-null summary of a callee defined *later*
    // in the translation unit -- summaries must be computed first so every
    // check_nonnull_flow() call below sees a complete picture regardless
    // of source order.
    check_may_return_null_summaries(vm);
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body)
            check_nonnull_flow(vm, fn);

    return vm->compiler.globals;
}

// parse() does not leave its file scope: it runs once per input, and once for
// the comptime program, which looks up runtime names through that scope. Between
// two inputs the driver calls cc_leave_top_file_scope() (parse_core.c), so one
// input does not see the other's declarations.

// The flags, open-construct state and attribute queues a parse sets and clears
// around a declaration, statement or expression. An error unwinds past the
// clearing, so a place that survives errors saves them and puts them back
// (restore also drops what the failed parse queued). A top-level entry zeroes
// them first.
CcParseTransient cc_parse_transient_save(VirtualMachine *vm) {
    Compiler        *c = &vm->compiler;
    CcParseTransient saved = {
        .in_type_lookahead   = c->in_type_lookahead,
        .in_const_gvar_init  = c->in_const_gvar_init,
        .in_constexpr_init   = c->in_constexpr_init,
        .in_bitfield_width   = c->in_bitfield_width,
        .in_generic_assoc    = c->in_generic_assoc,
        .draining_attrs     = c->draining_attrs,
        .type_name_candidate       = c->type_name_candidate,
        .pending_attrs      = c->pending_attrs,
        .pending_attrs_tail = c->pending_attrs_tail,
        .pending_param_attrs       = c->pending_param_attrs,
        .pending_structs     = c->pending_structs,
        .proto_params        = c->proto_params,
        .defer_attr_args     = c->defer_attr_args,
        .in_type_name        = c->in_type_name,
        .dead_code_depth     = c->dead_code_depth,
        .fn_nesting_depth    = c->fn_nesting_depth,
        .initializing_var    = c->initializing_var,
        .range               = c->range,
        .current_switch      = c->current_switch,
        .gotos               = c->gotos,
        .labels              = c->labels,
        .brk_label           = c->brk_label,
        .cont_label          = c->cont_label,
        .cur_cleanup_chain   = c->cur_cleanup_chain,
    };
    return saved;
}

CcParseTransient cc_parse_transient_reset(VirtualMachine *vm) {
    CcParseTransient saved = cc_parse_transient_save(vm);
    cc_parse_transient_restore(vm, &(CcParseTransient){0});
    return saved;
}

void cc_parse_transient_restore(VirtualMachine *vm, const CcParseTransient *t) {
    Compiler *c              = &vm->compiler;
    c->in_type_lookahead     = t->in_type_lookahead;
    c->in_const_gvar_init    = t->in_const_gvar_init;
    c->in_constexpr_init     = t->in_constexpr_init;
    c->in_bitfield_width     = t->in_bitfield_width;
    c->in_generic_assoc      = t->in_generic_assoc;
    c->draining_attrs = t->draining_attrs;
    c->type_name_candidate   = t->type_name_candidate;
    c->pending_attrs  = t->pending_attrs;
    c->pending_attrs_tail = t->pending_attrs_tail;
    c->pending_param_attrs   = t->pending_param_attrs;
    c->pending_structs       = t->pending_structs;
    c->proto_params          = t->proto_params;
    c->defer_attr_args       = t->defer_attr_args;
    c->in_type_name          = t->in_type_name;
    c->dead_code_depth       = t->dead_code_depth;
    c->fn_nesting_depth      = t->fn_nesting_depth;
    c->initializing_var      = t->initializing_var;
    c->range                 = t->range;
    c->current_switch        = t->current_switch;
    c->gotos                 = t->gotos;
    c->labels                = t->labels;
    c->brk_label             = t->brk_label;
    c->cont_label            = t->cont_label;
    c->cur_cleanup_chain     = t->cur_cleanup_chain;
}

// Parses a whole file into a fresh file scope of its own, adding its Objs in
// front of the live globals list. The session's scope, declaration map and
// current function are put back; the file's scope is returned for the caller
// to inspect and to free with hashmap_deinit_borrowed.
Scope *cc_parse_file_isolated(VirtualMachine *vm, Token *tok) {
    Scope  *saved_scope  = vm->compiler.scope;
    HashMap saved_decls  = hashmap_snapshot(&vm->compiler.global_decl_map);
    Obj    *saved_fn     = vm->compiler.current_fn;
    Obj    *saved_locals = vm->compiler.locals;
    CcParseTransient saved_transient = cc_parse_transient_reset(vm);

    vm->compiler.scope   = NULL;
    enter_scope(vm);
    Scope *file_scope = vm->compiler.scope;
    hashmap_deinit(&vm->compiler.global_decl_map);
    memset(&vm->compiler.global_decl_map, 0,
           sizeof(vm->compiler.global_decl_map));
    vm->compiler.current_fn = NULL;
    vm->compiler.locals     = NULL;

    // A parse error puts the session state back before it propagates.
    jmp_buf  jb;
    jmp_buf *saved_jb = vm->error_jmp_buf;
    vm->error_jmp_buf = &jb;
    bool failed       = setjmp(jb) != 0;
    if (!failed) {
        declare_builtin_functions(vm);
        parse_file_scope_decls(vm, tok, false);
    }
    vm->error_jmp_buf = saved_jb;

    hashmap_restore(&vm->compiler.global_decl_map, saved_decls);
    // An error leaves its block scopes open above the file scope.
    if (failed)
        for (Scope *sc = vm->compiler.scope; sc; sc = sc->next)
            free_scope_maps(sc);
    vm->compiler.scope      = saved_scope;
    vm->compiler.current_fn = saved_fn;
    vm->compiler.locals     = saved_locals;
    cc_parse_transient_restore(vm, &saved_transient);
    if (failed)
        longjmp(*saved_jb, 1);
    return file_scope;
}

// Exposed parsing functions for K's ast_parse API
Node *cc_parse_expr(VirtualMachine *vm, Token **rest, Token *tok) {
    return expr(vm, rest, tok);
}

Node *cc_parse_stmt(VirtualMachine *vm, Token **rest, Token *tok) {
    return stmt(vm, rest, tok);
}

int64_t cc_eval(VirtualMachine *vm, Node *node) {
    return eval(vm, node);
}

bool cc_is_const_expr(VirtualMachine *vm, Node *node) {
    return is_const_expr(vm, node);
}

double cc_eval_double(VirtualMachine *vm, Node *node) {
    return eval_double(vm, node);
}

void cc_init_parser(VirtualMachine *vm) {
    vm->compiler.error_var.name = "<error>";
    vm->compiler.error_var.ty   = ty_error;
}

// ---------------------------------------------------------------------
// REPL support
// ---------------------------------------------------------------------
// Parse and classify one top-level unit against the *persistent* global
// scope already installed on vm (see cc_run_repl in src/cccc/repl.c, which
// calls parse() once up front on an empty token stream to enter the global
// scope and declare builtins). Unlike parse(), this never enters/leaves scope
// and never resets vm->compiler.globals -- declarations accumulate across
// calls.
ReplUnitKind cc_parse_repl_unit(VirtualMachine *vm, Token *tok,
                                Node **out_expr) {
    *out_expr = NULL;
    if (!tok || tok->kind == TK_EOF)
        return REPL_UNIT_EMPTY;
    reject_raw_text(vm, tok);

    bool has_decls = false;
    while (tok->kind != TK_EOF) {
        if (is_file_scope_item(vm, tok)) {
            // A function definition would drop the temporaries of the
            // expressions before it.
            Obj *temps              = vm->compiler.locals;
            tok                     = parse_file_scope_decls(vm, tok, true);
            vm->compiler.locals     = temps;
            vm->compiler.current_fn = NULL;
            has_decls               = true;
            continue;
        }

        // Bare expression: the one REPL affordance with no equivalent at real
        // file scope.
        Token *start = tok;
        Node  *n     = expr(vm, &tok, tok);
        add_type(vm, n);
        if (equal(tok, ";"))
            tok = tok->next;
        else if (tok->kind != TK_EOF)
            error_tok(vm, tok, "unexpected token after expression: '%.*s'",
                      tok->len, tok->loc);
        if (*out_expr) {
            n = new_binary(vm, ND_COMMA, *out_expr, n, start);
            add_type(vm, n);
        }
        *out_expr = n;
    }

    if (!*out_expr)
        return REPL_UNIT_DECL;
    return has_decls ? REPL_UNIT_MIXED : REPL_UNIT_EXPR;
}
