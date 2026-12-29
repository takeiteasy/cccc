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

// `T(args)` builds a struct or union: <cccc/constructors.h> turns it on. It
// calls T's @ctor function, or fills the literal `(T){...}` one member at a
// time.

#include "./host.h"
#include "./parse_internal.h"

// The handler <cccc/constructors.h> registers for @ctor.
#define CTOR_HANDLER "__cccc_constructor"

bool cc_constructors_included(VirtualMachine *vm) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        if (!strcmp(m->name, CTOR_HANDLER))
            return true;
    return false;
}

// Token-only matching of C declarators, so that `T(...)` stays a type wherever
// C reads one. Each returns the token after its match, or NULL.

static Token *after_attributes(Token *tok) {
    for (Token *t; (t = skip_attribute(tok)) != tok;)
        tok = t;
    return tok;
}

static Token *match_params(VirtualMachine *vm, Token *tok);

typedef enum { UNNAMED = 1, NAMED = 2 } DeclaratorNames;

static bool is_qualifier(Token *tok) {
    return equal(tok, "const") || equal(tok, "volatile") ||
           equal(tok, "restrict") || equal(tok, "__restrict") ||
           (equal(tok, "_Atomic") && !equal(tok->next, "("));
}

// declarator = ("*" | "^" | qualifier)* (name | "(" declarator ")")? suffix*
static Token *match_declarator(VirtualMachine *vm, Token *tok, int names) {
    cc_stack_check(vm, tok);
    for (;;) {
        tok = after_attributes(tok);
        if (!equal(tok, "*") && !equal(tok, "^") && !is_qualifier(tok))
            break;
        tok = tok->next;
    }
    if (tok->kind == TK_IDENT) {
        if (!(names & NAMED))
            return NULL;
        tok = tok->next;
    } else {
        // As in C, a type name after "(" starts a parameter list where the
        // declarator may be nameless.
        bool params = (names & UNNAMED) && equal(tok, "(") &&
                      is_typename_ex(vm, after_attributes(tok->next), false);
        Token *inner = equal(tok, "(") && !equal(tok->next, ")") && !params
                           ? match_declarator(vm, tok->next, names)
                           : NULL;
        if (inner && equal(inner, ")"))
            tok = inner->next;
        else if (!(names & UNNAMED))
            return NULL;
    }
    for (;;) {
        tok = after_attributes(tok);
        if (equal(tok, "["))
            tok = skip_group(tok);
        else if (equal(tok, "("))
            tok = match_params(vm, tok);
        else
            return tok;
        if (!tok)
            return NULL;
    }
}

// The parameter list at `tok`, a "(".
static Token *match_params(VirtualMachine *vm, Token *tok) {
    if (equal(tok->next, ")"))
        return tok->next->next;
    do {
        tok = after_attributes(tok->next);
        if (equal(tok, "...")) {
            tok = tok->next;
            break;
        }
        bool typed = false;
        for (; is_typename_ex(vm, tok, false); tok = after_attributes(tok)) {
            // A second type name is the parameter's own name.
            if (tok->kind == TK_IDENT && typed)
                break;
            typed |= !is_qualifier(tok);
            bool tagged = equal(tok, "struct") || equal(tok, "union") ||
                          equal(tok, "enum");
            bool named = tok->kind == TK_IDENT;
            tok        = tok->next;
            if (tagged)
                tok = after_attributes(tok)->next;
            else if (!named && equal(tok, "(") &&
                     !equal(tok->next, "*") && !equal(tok->next, "^"))
                tok = skip_group(tok);
        }
        if (!typed)
            return NULL;
        tok = match_declarator(vm, tok, NAMED | UNNAMED);
        if (!tok)
            return NULL;
    } while (equal(tok, ","));
    return equal(tok, ")") ? tok->next : NULL;
}

static bool names_constructible(VirtualMachine *vm, Token *tok) {
    if (tok->kind != TK_IDENT || !equal(tok->next, "("))
        return false;
    Type *ty = find_typedef(vm, tok);
    return ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
           cc_constructors_included(vm);
}

// Whether the typedef name at `tok`, where a type name may stand, starts a
// construction: `(vec2(x)).y`, but not `(vec2(*)(void))p`.
bool cc_is_construction(VirtualMachine *vm, Token *tok) {
    if (!names_constructible(vm, tok))
        return false;
    Token *end = match_declarator(vm, tok->next, UNNAMED);
    return !end || end == tok->next ||
           !(equal(end, ")") || equal(end, ",") || equal(end, ":"));
}

// The same where a declaration may start: `vec2(v);` declares v.
bool cc_is_construction_stmt(VirtualMachine *vm, Token *tok) {
    if (!names_constructible(vm, tok))
        return false;
    Token *end = match_declarator(vm, tok->next, NAMED);
    return !end || equal(end, ".");
}

// Has cccc print the header `tok` is in, which the host compiler cannot read.
void cc_mark_unreadable_file(VirtualMachine *vm, const Token *tok) {
    const File *file = cc_token_used_in(tok);
    if (!file->is_system_header)
        cc_mark_cccc_only_file(vm, file->name);
}

// Marks the files with a `T(...)` or a member's default, which the host
// compiler cannot read. Before the parse, as mark_struct_function_files, so a
// typedef is known only by its shape; a file marked in vain is printed instead
// of included.
void cc_mark_construction_files(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode || !cc_constructors_included(vm))
        return;
    HashMap names = {};
    Token  *prev  = tok;
    for (; tok->kind != TK_EOF; prev = tok, tok = tok->next) {
        if (equal(tok, "typedef")) {
            bool aggregate = false;
            for (Token *t = tok->next; t->kind != TK_EOF && !equal(t, ";");) {
                aggregate |= equal(t, "struct") || equal(t, "union") ||
                             hashmap_get2(&names, t->loc, t->len);
                if (aggregate && t->kind == TK_IDENT &&
                    (equal(t->next, ";") || equal(t->next, ",")))
                    hashmap_put2(&names, t->loc, t->len, t);
                t = equal(t, "{") || equal(t, "(") || equal(t, "[")
                        ? skip_group(t)
                        : t->next;
            }
        } else if (equal(tok, "struct") || equal(tok, "union")) {
            Token *t = after_attributes(tok->next);
            if (t->kind == TK_IDENT)
                t = after_attributes(t->next);
            if (!equal(t, "{"))
                continue;
            for (t = t->next; t->kind != TK_EOF && !equal(t, "}");) {
                if (equal(t, "="))
                    cc_mark_unreadable_file(vm, t);
                t = equal(t, "{") || equal(t, "(") || equal(t, "[")
                        ? skip_group(t)
                        : t->next;
            }
        } else if (tok->kind == TK_IDENT && equal(tok->next, "(") &&
                   !equal(tok->next->next, "*") &&
                   ((prev->kind != TK_IDENT && prev->kind != TK_KEYWORD) ||
                    equal(prev, "return")) &&
                   hashmap_get2(&names, tok->loc, tok->len)) {
            cc_mark_unreadable_file(vm, tok);
        }
    }
    hashmap_deinit(&names);
}

// Checks that `T(...)` at `tok` may be used here. Returns T's @ctor function, or
// NULL when a literal is built.
Obj *cc_begin_construction(VirtualMachine *vm, Token *tok, Type *ty) {
    int         len  = tok->len;
    const char *name = tok->loc;
    if (vm->compiler.comptime.in_macro_mode)
        error_tok(vm, tok, "'%.*s(...)' does not apply in comptime code", len,
                  name);
    if (!cc_constructors_included(vm))
        error_tok(vm, tok, "'%.*s(...)' needs #include <cccc/constructors.h>",
                  len, name);
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        error_tok(vm, tok, "'%.*s(...)' needs a struct or union type", len,
                  name);
    MemberHook *hook = cc_find_constructor(vm, ty);
    if (!hook) {
        if (type_is_incomplete(ty))
            error_tok(vm, tok, "'%.*s' is an incomplete type", len, name);
        *cc_constructed(vm, ty) = true;
        return NULL;
    }
    if (vm->compiler.current_fn &&
        !strcmp(vm->compiler.current_fn->name, hook->fn->name))
        error_tok(vm, tok,
                  "'%.*s(...)' calls the constructor it is written in; use "
                  "'(%.*s){...}'",
                  len, name, len, name);
    return hook->fn;
}

// A union on the way to a member, and the member of it that holds a value.
typedef struct {
    Initializer *init;
    Member      *chosen;
    bool         by_default;
} UnionUse;

// `field` lies inside member `member` of `in`, itself inside `outer`.
typedef struct Choice {
    UnionUse            *in;
    Member              *member;
    bool                 first;
    const struct Choice *outer;
} Choice;

// A member that takes an argument, direct or of an anonymous struct or union.
typedef struct Field {
    struct Field *next;
    Member       *member;
    Initializer  *init;
    const Choice *choice;
    bool          given;
} Field;

typedef struct {
    Field  *fields;
    Field **tail;
} Construction;

static void collect_fields(VirtualMachine *vm, Construction *c,
                           Initializer *init, const Choice *outer) {
    UnionUse *use = NULL;
    if (init->ty->kind == TY_UNION) {
        use       = arena_alloc(&vm->compiler.parser_arena, sizeof *use);
        *use      = (UnionUse){.init = init};
    }
    bool first = true;
    for (Member *m = type_agg(init->ty)->members; m; m = m->next) {
        bool anonymous = !m->name && !m->is_bitfield;
        // Padding, or a flexible array.
        if ((!m->name && !anonymous) ||
            (m->ty->kind == TY_ARRAY && m->ty->array_len <= 0))
            continue;
        const Choice *choice = outer;
        if (use) {
            Choice *new = arena_alloc(&vm->compiler.parser_arena, sizeof *new);
            *new        = (Choice){use, m, first, outer};
            choice      = new;
        }
        first              = false;
        Initializer *child = init->children[m->idx];
        if (anonymous) {
            collect_fields(vm, c, child, choice);
            continue;
        }
        Field *f = arena_alloc(&vm->compiler.parser_arena, sizeof *f);
        *f       = (Field){.member = m, .init = child, .choice = choice};
        *c->tail = f;
        c->tail  = &f->next;
    }
}

// By position a union takes its first member.
static bool is_positional(const Field *f) {
    for (const Choice *c = f->choice; c; c = c->outer)
        if (!c->first)
            return false;
    return true;
}

// The union whose other member already holds a value, or NULL.
static const Choice *taken_union(const Field *f) {
    for (const Choice *c = f->choice; c; c = c->outer)
        if (c->in->chosen && c->in->chosen != c->member)
            return c;
    return NULL;
}

static void select_field(Field *f, bool by_default) {
    f->given = true;
    for (const Choice *c = f->choice; c; c = c->outer) {
        c->in->init->touched = true;
        c->in->init->mem     = c->in->chosen = c->member;
        c->in->by_default    = by_default;
    }
}

typedef struct {
    Initializer *init;
    Token       *name;
} MemberValue;

// One argument or default, the whole value of one member: a braced list, a
// string for a character array, or an expression.
static void parse_member_value(VirtualMachine *vm, Token **rest, Token *tok,
                               void *into) {
    MemberValue *value = into;
    Initializer *init  = value->init;
    Type        *ty    = init->ty;
    if (!equal(tok, "{") && !string_inits(vm, ty, tok)) {
        if (ty->kind == TY_STRUCT || ty->kind == TY_UNION || ty->is_vector) {
            init->touched = true;
            whole_initializer(vm, rest, tok, init);
            return;
        }
        if (ty->kind == TY_ARRAY)
            error_tok(vm, tok, "array member '%.*s' needs a braced list%s",
                      value->name->len, value->name->loc,
                      is_integer(ty->base) && ty->base->kind != TY_BOOL
                          ? " or a string literal"
                          : "");
    }
    initializer2(vm, rest, tok, init);
    if (is_init_splice_expr(init->expr))
        error_tok(vm, tok, "a construction cannot take a $@ splice");
}

static void give_argument(VirtualMachine *vm, Token **rest, Token *tok,
                          Field *f, Token *at) {
    Token *name = f->member->name;
    if (f->given)
        error_tok(vm, at, "member '%.*s' already has a value", name->len,
                  name->loc);
    const Choice *taken = taken_union(f);
    if (taken) {
        Token *other = taken->in->chosen->name;
        if (other)
            error_tok(vm, at,
                      "'%.*s' and '%.*s' are members of one union, which takes "
                      "one value",
                      other->len, other->loc, name->len, name->loc);
        error_tok(vm, at,
                  "'%.*s' is a member of a union that already has a value",
                  name->len, name->loc);
    }
    select_field(f, false);
    MemberValue value = {f->init, name};
    parse_member_value(vm, rest, tok, &value);
}

static void give_default(VirtualMachine *vm, const Construction *c, Field *f,
                         CustomAttrUse *use, Token *tok) {
    const Choice *taken = taken_union(f);
    if (taken && !taken->in->by_default)
        return;
    if (taken)
        error_tok(vm, use->tok, "two members of a union have a default");
    Token *prev = NULL;
    for (Token *t = use->raw; t->kind != TK_EOF; prev = t, t = t->next)
        for (const Field *o = c->fields; t->kind == TK_IDENT && o; o = o->next)
            if (cc_same_name(t, o->member->name) &&
                !(prev && (equal(prev, ".") || equal(prev, "->"))))
                error_tok(vm, t, "a default cannot name another member");
    bool chosen = false;
    for (const Choice *o = f->choice; o; o = o->outer)
        chosen |= o->in->chosen && !o->in->by_default;
    select_field(f, !chosen);
    MemberValue value = {f->init, f->member->name};
    cc_parse_default(vm, use, NULL, 0, tok, parse_member_value, &value);
}

// Whether a construction without a value for `f` is incomplete.
static bool is_required(const Field *f) {
    if (f->given || taken_union(f))
        return false;
    for (const Choice *c = f->choice; c; c = c->outer)
        if (!c->in->chosen && !c->first)
            return false;
    return true;
}

// Fills `init` from the arguments at `tok`, a "(", and the members' defaults.
void cc_construct_members(VirtualMachine *vm, Token **rest, Token *tok,
                          Initializer *init) {
    Construction c = {};
    c.tail         = &c.fields;
    init->touched  = true;
    collect_fields(vm, &c, init, NULL);

    Field *next  = c.fields;
    bool   keyed = false, first = true;
    for (tok = tok->next; !equal(tok, ")"); first = false) {
        if (!first)
            tok = skip(vm, tok, ",");
        Field *f = c.fields;
        if (cc_is_keyed_arg(tok)) {
            keyed      = true;
            Token *key = tok->next;
            while (f && !cc_same_name(key, f->member->name))
                f = f->next;
            if (!f)
                error_tok(vm, key, "no member named '%.*s'", key->len,
                          key->loc);
            give_argument(vm, &tok, key->next->next, f, key);
            continue;
        }
        if (keyed)
            error_tok(vm, tok, "positional argument after a keyed argument");
        while (next && !is_positional(next))
            next = next->next;
        if (!next)
            error_tok(vm, tok, "more arguments than members");
        give_argument(vm, &tok, tok, next, tok);
        next = next->next;
    }

    for (Field *f = c.fields; f; f = f->next) {
        CustomAttrUse *use = f->given ? NULL : cc_default_of(f->member->custom_attrs);
        if (use)
            give_default(vm, &c, f, use, tok);
    }
    for (const Field *f = c.fields; f; f = f->next)
        if (is_required(f))
            error_tok(vm, tok, "no value for member '%.*s'",
                      f->member->name->len, f->member->name->loc);
    *rest = tok->next;
}

// `= value` after a member, the same as @default(value). Returns the token
// after it.
Token *cc_member_default(VirtualMachine *vm, Token *tok, Member *mem) {
    if (!cc_constructors_included(vm))
        error_tok(vm, tok,
                  "a member's default value needs #include "
                  "<cccc/constructors.h>");
    CustomAttrUse *use =
        arena_alloc(&vm->compiler.parser_arena, sizeof(CustomAttrUse));
    *use = (CustomAttrUse){
        .name = "default", .tok = tok, .handled = true, .is_default = true};
    Token *t = tok->next;
    for (int depth = 0; t->kind != TK_EOF; t = t->next) {
        if (!depth && (equal(t, ",") || equal(t, ";") || equal(t, "}")))
            break;
        if (after_attributes(t) != t)
            error_tok(vm, t, "an attribute goes before the default value");
        depth += equal(t, "(") || equal(t, "[") || equal(t, "{");
        depth -= equal(t, ")") || equal(t, "]") || equal(t, "}");
    }
    use->raw = cc_copy_tokens(vm, tok->next, t);
    if (!use->raw)
        error_tok(vm, t, "expected an expression");
    CustomAttrUse **link = &mem->custom_attrs;
    while (*link)
        link = &(*link)->next;
    *link = use;
    return t;
}

void cc_check_member_defaults(VirtualMachine *vm, const Member *members) {
    if (vm->compiler.in_type_lookahead)
        return;
    for (const Member *m = members; m; m = m->next) {
        const CustomAttrUse *seen = NULL;
        for (CustomAttrUse *use = m->custom_attrs; use; use = use->next) {
            if (!use->is_default)
                continue;
            const char *problem =
                !cc_constructors_included(vm)
                    ? "@default on a struct member needs #include "
                      "<cccc/constructors.h>"
                : seen      ? "a member takes one default"
                : !use->raw || use->raw->kind == TK_EOF
                    ? "@default needs a value"
                : !m->name  ? "a member without a name takes no default"
                : m->ty->kind == TY_ARRAY && m->ty->array_len <= 0
                    ? "a flexible array member takes no default"
                    : NULL;
            if (problem)
                error_tok(vm, use->tok, "%s", problem);
            seen = use;
        }
    }
}

static void parse_default_object(VirtualMachine *vm, Token **rest, Token *tok,
                                 void *into) {
    Obj *var                      = *(Obj **)into;
    Obj *outer                    = vm->compiler.initializing_var;
    vm->compiler.initializing_var = var;
    Node *init                    = lvar_initializer(vm, rest, tok, var);
    add_type(vm, init);
    vm->compiler.initializing_var = outer;
    *(Node **)into = new_binary(vm, ND_COMMA, init, new_var_node(vm, var, tok),
                                tok);
}

// The default of `mem` as an object of the current function, or NULL.
Node *cc_member_default_value(VirtualMachine *vm, Member *mem, Token *tok) {
    CustomAttrUse *use = cc_default_of(mem->custom_attrs);
    if (!use)
        return NULL;
    Obj *var = new_lvar(vm, "", 0, unqualified(vm, mem->ty));
    union {
        Obj  *var;
        Node *value;
    } object = {.var = var};
    cc_parse_default(vm, use, NULL, 0, tok, parse_default_object, &object);
    // Not before: the "(" of a value would start a construction.
    var->is_compound_literal = true;
    add_type(vm, object.value);
    return object.value;
}
