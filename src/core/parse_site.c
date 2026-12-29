#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

// The parser reaches comptime only through the functions here. Each hands a
// ParseSite to the handler the comptime engine installs (cc_parse_site_default,
// set in cc_init); a core built without one has no comptime.

ParseSiteFn cc_parse_site_default;

static void need_handler(VirtualMachine *vm, Token *tok) {
    error_tok(vm, tok, "internal error: comptime is not available");
}

static bool args_contain_macro_call(Node *arg) {
    for (; arg; arg = arg->next)
        if (cc_expr_contains_macro_call(arg))
            return true;
    return false;
}

bool cc_expr_contains_macro_call(Node *node) {
    if (!node)
        return false;
    if (node->kind == ND_MACRO_CALL)
        return true;
    return cc_expr_contains_macro_call(node->lhs) ||
           cc_expr_contains_macro_call(node->rhs) ||
           cc_expr_contains_macro_call(node_ctl(node)->cond) ||
           cc_expr_contains_macro_call(node_ctl(node)->then) ||
           cc_expr_contains_macro_call(node_ctl(node)->els) ||
           cc_expr_contains_macro_call(node_atom(node)->cas_addr) ||
           cc_expr_contains_macro_call(node_atom(node)->cas_old) ||
           cc_expr_contains_macro_call(node_atom(node)->cas_new) ||
           args_contain_macro_call(node->args);
}

// A call passes every fixed parameter, and more only to a variadic macro.
void cc_check_macro_arity(VirtualMachine *vm, MacroFn *pm, Token *tok,
                          int arg_count) {
    if (pm->is_variadic && arg_count < pm->fixed_param_count)
        error_tok(vm, tok,
                  "macro '%s' called with %d arguments; expected at least %d",
                  pm->name, arg_count, pm->fixed_param_count);
    if (!pm->is_variadic && arg_count != pm->fixed_param_count)
        error_tok(vm, tok, "macro '%s' called with %d arguments; expected %d",
                  pm->name, arg_count, pm->fixed_param_count);
}

// Tells a genuinely undefined identifier apart from a runtime-TU global that
// the comptime declaration index saw and declined to splice in (non-constant
// initializer, or declared outside the primary file).
bool cc_is_dropped_comptime_global(VirtualMachine *vm, const char *name,
                                   int len) {
    for (int i = 0; i < vm->compiler.comptime.comptime_dropped_globals.len; i++) {
        char *g = vm->compiler.comptime.comptime_dropped_globals.data[i];
        if (g && (int)strlen(g) == len && strncmp(g, name, len) == 0)
            return true;
    }
    return false;
}

Node *cc_expand_const_macro_calls(VirtualMachine *vm, Node *node) {
    if (!node || !cc_expr_contains_macro_call(node))
        return node;
    if (!vm->compiler.parse_site)
        need_handler(vm, node->tok);
    ParseSite site = {.kind = SITE_CONST_EXPR, .tok = node->tok, .node = node};
    vm->compiler.parse_site(vm, &site);
    return site.node;
}

Node *cc_eager_expand_macro_call(VirtualMachine *vm, Node *node) {
    if (!node)
        return NULL;
    if (!vm->compiler.parse_site)
        need_handler(vm, node->tok);
    ParseSite site = {
        .kind = SITE_EAGER_EXPAND, .tok = node->tok, .node = node};
    vm->compiler.parse_site(vm, &site);
    return site.node;
}

MacroFn *cc_struct_functions_handler(VirtualMachine *vm) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        if (m->takes_struct_functions)
            return m;
    return NULL;
}

void cc_struct_function_decls(VirtualMachine *vm, PendingStruct *owner,
                              Token *name) {
    ParseSite site = {.kind  = SITE_STRUCT_FNS,
                      .tok   = name,
                      .fn    = cc_struct_functions_handler(vm),
                      .owner = owner};
    vm->compiler.parse_site(vm, &site);
}

void cc_execute_attribute_macro(VirtualMachine *vm, MacroFn *pm, Token *tok,
                                AttrTarget *target, Node *args, int arg_count) {
    if (!vm->compiler.parse_site)
        need_handler(vm, tok);
    ParseSite site = {.kind   = SITE_ATTR,
                      .tok    = tok,
                      .fn     = pm,
                      .target = target,
                      .args   = args,
                      .argc   = arg_count};
    vm->compiler.parse_site(vm, &site);
}

// A resolver splices the declaration a name needs into the parse; true means
// retry the lookup.
static bool resolve_name(VirtualMachine *vm, ParseSiteKind kind,
                         Token *name_tok) {
    if (!vm->compiler.parse_site)
        return false;
    ParseSite site = {.kind = kind, .tok = name_tok};
    vm->compiler.parse_site(vm, &site);
    return site.done;
}

bool cc_comptime_resolve_typename(VirtualMachine *vm, Token *name_tok) {
    return resolve_name(vm, SITE_RESOLVE_TYPENAME, name_tok);
}

bool cc_comptime_resolve_tag(VirtualMachine *vm, Token *name_tok) {
    return resolve_name(vm, SITE_RESOLVE_TAG, name_tok);
}

bool cc_comptime_resolve_var(VirtualMachine *vm, Token *name_tok) {
    return resolve_name(vm, SITE_RESOLVE_VAR, name_tok);
}

// The registered hooks are keyed by the unqualified struct, so a qualified
// copy of the type finds them too.
static Type *hook_key(Type *ty) {
    while (ty->origin)
        ty = ty->origin;
    return ty;
}

static bool hook_name_is(const MemberHook *h, const char *name, int len) {
    return (int)strlen(h->name) == len && !memcmp(h->name, name, (size_t)len);
}

MemberHook *cc_add_member_hook(VirtualMachine *vm, MemberHook hook) {
    int len = (int)strlen(hook.name);
    hook.ty = hook_key(hook.ty);
    for (int i = 0; i < vm->compiler.num_member_hooks; i++) {
        MemberHook *h = &vm->compiler.member_hooks[i];
        if (h->ty == hook.ty && hook_name_is(h, hook.name, len))
            return h;
    }
    if (vm->compiler.num_member_hooks == vm->compiler.member_hooks_cap) {
        int         cap   = vm->compiler.member_hooks_cap * 2 + 8;
        MemberHook *grown = arena_alloc(&vm->compiler.parser_arena,
                                        (size_t)cap * sizeof *grown);
        if (vm->compiler.num_member_hooks)
            memcpy(grown, vm->compiler.member_hooks,
                   (size_t)vm->compiler.num_member_hooks * sizeof *grown);
        vm->compiler.member_hooks     = grown;
        vm->compiler.member_hooks_cap = cap;
    }
    hook.name = arena_strndup(vm, hook.name, len);
    vm->compiler.member_hooks[vm->compiler.num_member_hooks++] = hook;
    return NULL;
}

MemberHook *cc_find_member_hook(VirtualMachine *vm, Type *ty,
                                const Token *name) {
    Type *key = hook_key(ty);
    for (int i = 0; i < vm->compiler.num_member_hooks; i++) {
        MemberHook *h = &vm->compiler.member_hooks[i];
        if (h->ty == key && hook_name_is(h, name->loc, name->len))
            return h;
    }
    return NULL;
}

void cc_note_missed_lookup(VirtualMachine *vm, Type *ty, const char *name,
                           bool is_static, Token *tok) {
    MissedLookup *m = arena_alloc(&vm->compiler.parser_arena, sizeof *m);
    *m = (MissedLookup){.next = vm->compiler.missed_lookups,
                        .ty   = hook_key(ty),
                        .name = arena_strdup(vm, name),
                        .tok  = tok,
                        .is_static = is_static};
    vm->compiler.missed_lookups = m;
}

void cc_check_missed_lookup(VirtualMachine *vm, Type *ty, const char *name,
                            bool is_static, Token *tok) {
    for (MissedLookup *m = vm->compiler.missed_lookups; m; m = m->next)
        if (m->ty == hook_key(ty) && m->is_static == is_static &&
            !strcmp(m->name, name))
            error_tok(vm, tok,
                      "'%s' for '%s' has to be declared before line %d of %s, "
                      "which generated a function without it",
                      name, cc_type_spelling(vm, ty), m->tok->line_no,
                      m->tok->file->display_name ? m->tok->file->display_name
                                                 : m->tok->file->name);
}

Obj *cc_type_method(VirtualMachine *vm, Type *ty, const char *name,
                    bool is_static, Token *tok) {
    Token       word = {.loc = (char *)name, .len = (int)strlen(name)};
    MemberHook *h    = cc_find_member_hook(vm, ty, &word);
    if (h && h->is_method && h->is_static == is_static)
        return h->fn;
    if (tok && ty->size >= 0)
        cc_note_missed_lookup(vm, ty, name, is_static, tok);
    return NULL;
}

// The function T(...) calls, or NULL. No member can have the hook's name.
MemberHook *cc_find_constructor(VirtualMachine *vm, Type *ty) {
    Token name = {.loc = CONSTRUCTOR_HOOK, .len = sizeof CONSTRUCTOR_HOOK - 1};
    return vm->compiler.num_member_hooks ? cc_find_member_hook(vm, ty, &name)
                                         : NULL;
}

// Whether T(...) built a literal, noted on the type all its copies share.
bool *cc_constructed(VirtualMachine *vm, Type *ty) {
    return &type_agg_mut(vm, hook_key(ty))->constructed;
}

// Runs `hook` on the receiver lvalue and the call's parsed arguments; the
// result is typed in place like parsed code.
Node *cc_member_hook_call(VirtualMachine *vm, Obj *hook, Node *recv, Node *args,
                          int argc, Token *name) {
    if (!vm->compiler.parse_site)
        need_handler(vm, name);
    ParseSite site = {.kind = SITE_MEMBER_CALL,
                      .tok  = name,
                      .node = recv,
                      .args = args,
                      .argc = argc,
                      .hook = hook};
    vm->compiler.parse_site(vm, &site);
    add_type(vm, site.node);
    return site.node;
}

// A `__builtin_*` prototype of reflection.h: the engine reads its handle and
// pointer parameters. Other declarations never reach the handler.
void cc_note_builtin_signature(VirtualMachine *vm, const char *name,
                               const Type *fn_ty, const char *file) {
    if (!name || strncmp(name, "__builtin_", 10) != 0 ||
        !vm->compiler.parse_site)
        return;
    ParseSite site = {
        .kind = SITE_NOTE_SIGNATURE, .name = name, .ty = fn_ty, .file = file};
    vm->compiler.parse_site(vm, &site);
}

// `__cccc_reflect` handed comptime a Type or Obj pointer.
void cc_note_comptime_handle(VirtualMachine *vm, const void *p, int kind) {
    if (!vm->compiler.parse_site)
        return;
    ParseSite site = {.kind = SITE_NOTE_HANDLE, .ptr = p, .handle_kind = kind};
    vm->compiler.parse_site(vm, &site);
}
