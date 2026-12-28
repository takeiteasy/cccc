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

// Arguments a call names (`f(.b = 2)`) or leaves to the parameter's @default.
// <cccc/arguments.h> turns both on.

#include "./parse_internal.h"
#include <setjmp.h>

// The handler <cccc/arguments.h> registers for @default.
#define DEFAULT_HANDLER "__cccc_default_argument"

bool cc_is_default_handler(const MacroFn *handler) {
    return !strcmp(handler->name, DEFAULT_HANDLER);
}

static bool arguments_included(VirtualMachine *vm) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        if (cc_is_default_handler(m))
            return true;
    return false;
}

bool cc_same_name(const Token *a, const Token *b) {
    return a && b && a->len == b->len &&
           !memcmp(a->loc, b->loc, (size_t)a->len);
}

bool cc_is_keyed_arg(Token *tok) {
    return equal(tok, ".") && tok->next->kind == TK_IDENT &&
           equal(tok->next->next, "=");
}

// Marks the files with a keyed argument, which the host compiler cannot read.
// Before the parse, as mark_struct_function_files.
void cc_mark_keyed_arg_files(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode || !arguments_included(vm))
        return;
    // The open brackets; `.name =` in braces is a designator.
    char *open  = NULL;
    int   depth = 0, cap = 0;
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if (equal(tok, "(") || equal(tok, "[") || equal(tok, "{")) {
            if (depth == cap)
                open = realloc(open, (size_t)(cap = cap * 2 + 64));
            open[depth++] = *tok->loc;
        } else if (equal(tok, ")") || equal(tok, "]") || equal(tok, "}")) {
            depth -= depth > 0;
        } else if (!equal(tok, ",")) {
            continue;
        }
        if (depth && open[depth - 1] == '(' && cc_is_keyed_arg(tok->next))
            cc_mark_cccc_only_file(vm, cc_token_used_in(tok->next)->name);
    }
    free(open);
}

// Parses `.name = value` at `tok` into the list `keyed`, or returns false.
bool cc_keyed_arg(VirtualMachine *vm, Token **rest, Token *tok,
                  KeyedArg **keyed) {
    if (!cc_is_keyed_arg(tok)) {
        if (*keyed && !equal(tok, ")"))
            error_tok(vm, tok, "positional argument after a keyed argument");
        return false;
    }
    cc_reject_keyed_arg(vm, tok, NULL);
    KeyedArg *k = arena_alloc(&vm->compiler.parser_arena, sizeof(KeyedArg));
    *k          = (KeyedArg){.key = tok->next};
    k->value    = assign(vm, rest, tok->next->next->next);
    add_type(vm, k->value);
    while (*keyed)
        keyed = &(*keyed)->next;
    *keyed = k;
    return true;
}

// Reports a key at `tok` in a call that takes none: `why`, or that the header
// is missing.
void cc_reject_keyed_arg(VirtualMachine *vm, Token *tok, const char *why) {
    if (!cc_is_keyed_arg(tok))
        return;
    if (vm->compiler.comptime.in_macro_mode)
        why = "keyed arguments do not apply to a call in comptime code";
    else if (!arguments_included(vm))
        why = "keyed arguments need #include <cccc/arguments.h>";
    if (why)
        error_tok(vm, tok, "%s", why);
}

// The tokens from `first` to `last`, which ends the copy and gives an error there
// its position. NULL when there are none before it.
Token *cc_copy_tokens(VirtualMachine *vm, Token *first, Token *last) {
    Token head = {}, *cur = &head;
    for (Token *t = first;; t = t->next) {
        Token *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
        token_assign(vm, copy, t);
        cur = cur->next = copy;
        if (t == last)
            break;
    }
    cur->kind = TK_EOF;
    cur->next = NULL;
    return head.next->kind == TK_EOF ? NULL : head.next;
}

CustomAttrUse *cc_default_of(CustomAttrUse *uses) {
    while (uses && !uses->is_default)
        uses = uses->next;
    return uses;
}

static CustomAttrUse *default_of(const Type *param) {
    return cc_default_of(type_attrs(param)->custom_attrs);
}

// The highest 1-based position of a parameter in `params` whose name the
// attribute's argument uses, and in `at` the first token that names `from` or a
// later one. Member names after `.` and `->` do not count.
static int highest_named(const CustomAttrUse *use, const Type *params, int from,
                         Token **at) {
    int    highest = 0, depth = 0;
    Token *prev = NULL;
    for (Token *tok = use->tok->next; tok->kind != TK_EOF;
         prev = tok, tok = tok->next) {
        depth += equal(tok, "(") - equal(tok, ")");
        if (depth <= 0)
            break;
        if (tok->kind != TK_IDENT ||
            (prev && (equal(prev, ".") || equal(prev, "->"))))
            continue;
        int pos = 1;
        for (const Type *p = params; p; p = p->next, pos++) {
            if (!cc_same_name(tok, p->param_name))
                continue;
            if (pos > highest)
                highest = pos;
            if (pos >= from && at && !*at)
                *at = tok;
            break;
        }
    }
    return highest;
}

// Whether an argument cannot go to a temporary: a mark that names a parameter,
// as in `int *@count(n) p`, is checked at the call, and a const member cannot
// be assigned.
static bool stays_in_call(Type *param, const Type *params) {
    if (cc_has_const_member(param))
        return true;
    for (CustomAttrUse *use = type_attrs(param)->custom_attrs; use;
         use                = use->next)
        if (!use->is_default && highest_named(use, params, 0, NULL))
            return true;
    return false;
}

static void check_names_can_move(VirtualMachine *vm, const CustomAttrUse *use,
                                 Type *params) {
    for (Type *p = params; p; p = p->next)
        for (Token *tok = use->raw; stays_in_call(p, params) &&
                                    tok->kind != TK_EOF;
             tok = tok->next)
            if (tok->kind == TK_IDENT && cc_same_name(tok, p->param_name))
                error_tok(vm, tok,
                          cc_has_const_member(p)
                              ? "a @default cannot name '%.*s', which has a "
                                "const member"
                              : "a @default cannot name '%.*s', whose own mark "
                                "names a parameter",
                          tok->len, tok->loc);
}

// Checks the defaults of one parameter list and gives each the list its names
// refer to.
void cc_check_param_defaults(VirtualMachine *vm, Type *params) {
    bool seen = false;
    int  pos  = 1;
    for (Type *p = params; p; p = p->next, pos++) {
        CustomAttrUse *use = default_of(p);
        if (!use) {
            if (seen)
                error_tok(vm, p->param_name ? p->param_name : p->param_name_pos,
                          "a parameter after one with a @default needs a "
                          "@default");
            continue;
        }
        seen        = true;
        use->params = params;
        if (!use->raw)
            error_tok(vm, use->tok, "@default needs a value");
        Token *at      = NULL;
        int    highest = highest_named(use, params, pos, &at);
        if (at)
            error_tok(vm, at,
                      highest == pos
                          ? "a @default cannot name its own parameter"
                          : "a @default can only name an earlier parameter");
        if (highest)
            check_names_can_move(vm, use, params);
    }
}

static Node *value_for(const KeyedArg *keyed, const Type *param) {
    for (; keyed; keyed = keyed->next)
        if (cc_same_name(keyed->key, param->param_name))
            return keyed->value;
    return NULL;
}

static void check_keys(VirtualMachine *vm, const CallCheck *cc,
                       const KeyedArg *keyed) {
    for (const KeyedArg *k = keyed; k; k = k->next) {
        const char *problem = NULL;
        int         pos     = 1;
        const Type *p       = cc->fn_ty->params;
        while (p && !cc_same_name(k->key, p->param_name))
            p = p->next, pos++;
        if (!p)
            problem = "no parameter named '%.*s'";
        else if (pos < cc->index)
            problem = "parameter '%.*s' already has a positional argument";
        for (const KeyedArg *e = keyed; !problem && e != k; e = e->next)
            if (cc_same_name(k->key, e->key))
                problem = "parameter '%.*s' is given twice";
        if (problem)
            error_tok(vm, k->key, (char *)problem, k->key->len, k->key->loc);
    }
}

// A temporary for the argument of a parameter that a default names.
static Obj *argument_temp(VirtualMachine *vm, Type *param, Token *tok) {
    Type *ty = unqualified(vm, param);
    if (vm->compiler.current_fn)
        return new_lvar(vm, "", 0, ty);
    if (!vm->compiler.unevaluated)
        error_tok(vm, tok,
                  "a @default that names a parameter needs a call inside a "
                  "function");
    Obj *obj = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(obj, 0, sizeof(Obj));
    obj->ty       = ty;
    obj->align    = ty->align;
    obj->is_local = true;
    return obj;
}

// Parses a default for one call. Its names are those of the file scope and the
// earlier parameters, held in `temps`; a local of the caller is not visible.
void cc_parse_default(VirtualMachine *vm, CustomAttrUse *use, Obj **temps,
                      int pos, Token *tok, DefaultParser parse, void *into) {
    if (use->expanding)
        error_tok(vm, tok, "a @default cannot leave out its own argument");
    Scope *saved = vm->compiler.scope, *file = saved;
    while (file->next)
        file = file->next;
    vm->compiler.scope = file;
    // A compound literal is a local of the caller when there is one.
    bool inner = saved != file;
    for (int i = 1; i < pos; i++)
        inner |= temps[i] != NULL;
    if (inner)
        enter_scope(vm);
    int i = 1;
    for (Type *p = use->params; p && i < pos; p = p->next, i++)
        if (p->param_name && temps[i])
            push_scope(vm, p->param_name->loc, p->param_name->len)->var =
                temps[i];

    use->expanding = true;
    // An error may leave through a longjmp, and the REPL calls again.
    jmp_buf *outer = vm->error_jmp_buf, local;
    if (outer) {
        vm->error_jmp_buf = &local;
        if (setjmp(local)) {
            use->expanding     = false;
            vm->compiler.scope = saved;
            vm->error_jmp_buf  = outer;
            longjmp(*outer, 1);
        }
    }
    Token *end;
    parse(vm, &end, use->raw, into);
    if (end->kind != TK_EOF)
        error_tok(vm, end, "@default takes one value");
    use->expanding    = false;
    vm->error_jmp_buf = outer;

    if (inner)
        leave_scope(vm);
    vm->compiler.scope = saved;
}

static void parse_argument(VirtualMachine *vm, Token **rest, Token *tok,
                           void *into) {
    Node *arg = assign(vm, rest, tok);
    add_type(vm, arg);
    *(Node **)into = arg;
}

// Puts `arg` in a temporary: the store joins `*prelude` and the read replaces
// the argument.
static Node *hoist_argument(VirtualMachine *vm, Node *arg, Obj *temp,
                            Node **prelude, Token *tok) {
    Node *store =
        new_binary(vm, ND_ASSIGN, new_var_node(vm, temp, tok), arg, tok);
    *prelude =
        *prelude ? new_binary(vm, ND_COMMA, *prelude, store, tok) : store;
    Node *read = new_var_node(vm, temp, tok);
    add_type(vm, read);
    return read;
}

// Supplies the parameters a call leaves out, from its keys and the parameters'
// defaults, up to the first with neither. When a default names a parameter, the
// arguments up to that one are stored in temporaries ahead of the call, in
// order; returns those stores or NULL.
Node *cc_fill_arguments(VirtualMachine *vm, CallCheck *cc, Node *head,
                        Node **tail, KeyedArg *keyed, bool direct, Token *tok) {
    if (keyed && !direct)
        error_tok(vm, keyed->key,
                  "keyed arguments need a direct call to a function");
    if (keyed && cc->deferred)
        error_tok(vm, keyed->key,
                  "keyed arguments cannot follow a $@ splice");
    if (cc->deferred || !direct)
        return NULL;
    check_keys(vm, cc, keyed);

    int count = 0, extent = 0, pos = cc->index;
    for (Type *p = cc->fn_ty->params; p; p = p->next)
        count++;
    for (Type *p = cc->param_ty; p; p = p->next, pos++) {
        CustomAttrUse *use = default_of(p);
        if (value_for(keyed, p) || !use)
            continue;
        int highest = highest_named(use, use->params, pos, NULL);
        if (highest > extent)
            extent = highest;
    }
    Obj **temps = arena_alloc(&vm->compiler.parser_arena,
                              sizeof(Obj *) * (size_t)(count + 2));
    memset(temps, 0, sizeof(Obj *) * (size_t)(count + 2));

    Node *prelude = NULL;
    pos           = 1;
    Type *param   = cc->fn_ty->params;
    Node *prev    = head;
    for (Node *arg = head->next; arg && pos <= extent;
         pos++, param = param->next, prev = arg, arg = arg->next) {
        if (stays_in_call(param, cc->fn_ty->params))
            continue;
        Node *next = arg->next;
        arg->next  = NULL;
        temps[pos] = argument_temp(vm, param, tok);
        arg        = hoist_argument(vm, arg, temps[pos], &prelude, tok);
        arg->next  = next;
        prev->next = arg;
        if (!next)
            *tail = arg;
    }

    while ((param = cc->param_ty)) {
        pos       = cc->index;
        Node *arg = value_for(keyed, param);
        CustomAttrUse *use = default_of(param);
        if (!arg && use)
            cc_parse_default(vm, use, temps, pos, tok, parse_argument, &arg);
        if (!arg)
            break;
        arg = call_check_arg(vm, cc, arg, tok);
        if (!arg)
            break;
        if (pos <= extent && !stays_in_call(param, cc->fn_ty->params)) {
            temps[pos] = argument_temp(vm, param, tok);
            arg        = hoist_argument(vm, arg, temps[pos], &prelude, tok);
        }
        *tail = (*tail)->next = arg;
    }
    return prelude;
}
