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

// User-defined operators: binding `[[cccc::operator(...)]]` attributes,
// matching a spelling against the token stream and lowering a use to its callee.

#include "./parse_internal.h"

static const struct {
    const char *op;
    int         level;
} c_levels[] = {
    {"*", 130}, {"/", 130},  {"%", 130},  {"+", 120}, {"-", 120},
    {"<<", 110}, {">>", 110}, {"<", 90},  {">", 90},  {"<=", 90},
    {">=", 90},  {"==", 80},  {"!=", 80}, {"&", 70},  {"^", 60},
    {"|", 50},   {"&&", 40},  {"||", 30},
};

// The distinct levels above, tightest first, with the ends `above("*")` and
// `below("||")` measure against.
static const int level_ladder[] = {150, 130, 120, 110, 90, 80,
                                   70,  60,  50,  40,  30, 10};

// ---------------------------------------------------------------------------
// Matching
// ---------------------------------------------------------------------------

static bool in_list(const char *s, size_t len, const char *const *list) {
    for (; *list; list++)
        if (strlen(*list) == len && strncmp(s, *list, len) == 0)
            return true;
    return false;
}

static bool is_word(const char *s) {
    return isalpha((unsigned char)*s) || *s == '_';
}

// The token after `s` when `tok` is that word, or adjacent punctuators from
// `tok` spell it.
static Token *match_spelling(Token *tok, const char *s) {
    if (is_word(s))
        return tok->kind == TK_IDENT && equal(tok, s) ? tok->next : NULL;
    size_t len = strlen(s), pos = 0;
    Token *t = tok;
    while (pos < len) {
        if (t->kind != TK_PUNCT || (t != tok && t->has_space) ||
            (size_t)t->len > len - pos ||
            strncmp(t->loc, s + pos, (size_t)t->len) != 0)
            return NULL;
        pos += (size_t)t->len;
        t = t->next;
    }
    return t;
}

// Whether `tok` spells an operator bound to a comptime function, in any file.
bool cc_is_comptime_operator(VirtualMachine *vm, Token *tok) {
    const StringArray *ops = &vm->compiler.comptime_operators;
    for (int i = 0; i < ops->len; i++)
        if (match_spelling(tok, ops->data[i]))
            return tok->kind == TK_PUNCT || !find_var(vm, tok);
    return false;
}

// The longest operator of `fixity` spelled at `tok`. A name in scope hides a
// word.
const OperatorDef *cc_operator_at(VirtualMachine *vm, Token *tok,
                                  OperatorFixity fixity, Token **rest) {
    if (tok->kind != TK_PUNCT && tok->kind != TK_IDENT)
        return NULL;
    if (!vm->compiler.operator_first[(unsigned char)tok->loc[0]])
        return NULL;

    const OperatorDef *best     = NULL;
    Token             *best_end = NULL;
    size_t             best_len = 0;

    for (Scope *sc = vm->compiler.scope; sc; sc = sc->next) {
        for (const OperatorDef *d = sc->operators; d; d = d->next) {
            Token *end;
            if (d->fixity == fixity && strlen(d->spelling) > best_len &&
                (end = match_spelling(tok, d->spelling))) {
                best     = d;
                best_end = end;
                best_len = strlen(d->spelling);
            }
        }
        // The comptime program does not see the runtime file's definitions.
        if (vm->compiler.comptime.in_macro_mode && sc == vm->compiler.comptime.macro_file_scope)
            break;
    }

    if (best && tok->kind == TK_IDENT && find_var(vm, tok))
        return NULL;
    if (best && rest)
        *rest = best_end;
    return best;
}

// Whether `tok` may call the function of the C operator `sym`: `+=` and `++`
// call that of `+`.
static bool may_use_overload(Token *tok, const char *sym) {
    char c = *tok->loc;
    if (!strcmp(sym, "=="))
        return equal(tok, "==") || equal(tok, "!=");
    if (!strcmp(sym, "<=>"))
        return (c == '<' || c == '>') && (tok->len == 1 || tok->loc[1] == '=');
    if (!strcmp(sym, "[]"))
        return c == '[';
    size_t len = strlen(sym);
    if (tok->len < (int)len || strncmp(tok->loc, sym, len))
        return false;
    return tok->len == (int)len || tok->loc[len] == '=' ||
           ((c == '+' || c == '-') && tok->loc[1] == c);
}

// Whether a word at `tok` may be a prefix operator rather than the name of
// something. A header that only has a member of that name stays readable.
static bool may_use_word(const Token *prev, const Token *tok) {
    static const char *const names[] = {".",     "->",   "struct", "union",
                                        "enum",  "goto", NULL};
    static const char *const starts[] = {"(", "&", "*",  "+",  "-",
                                         "~", "!", "^", "++", "--", NULL};
    const Token *next = tok->next;
    return tok->kind == TK_IDENT &&
           !(prev && (prev->kind == TK_IDENT ||
                      in_list(prev->loc, (size_t)prev->len, names))) &&
           (next->kind != TK_PUNCT ||
            in_list(next->loc, (size_t)next->len, starts));
}

// Marks the files that define or use an operator, which the host compiler
// cannot read. Before the parse, as mark_struct_function_files. The types are
// not known yet, so a C operator counts in every function body after its first
// overload.
void cc_mark_operator_files(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode)
        return;
    StringArray spellings = {}, overloads = {};
    int         depth = 0; // of braces, from a function body's
    Token      *prev  = NULL;
    bool        first[256] = {};
    for (; tok->kind != TK_EOF; prev = tok, tok = tok->next) {
        if (overloads.len) {
            if (equal(tok, "{") && (depth || (prev && equal(prev, ")"))))
                depth++;
            else if (depth && equal(tok, "}"))
                depth--;
            for (int i = 0; depth && tok->kind == TK_PUNCT && i < overloads.len;
                 i++)
                if (may_use_overload(tok, overloads.data[i])) {
                    cc_mark_unreadable_file(vm, tok);
                    break;
                }
        }
        Token *params = cc_operator_params(tok);
        if (params) { // `operator+(` in a struct body
            Token      *sym = tok->next;
            char        s[8];
            const char *found;
            snprintf(s, sizeof s, "%.*s%.*s", sym->len, sym->loc,
                     sym->next == params ? 0 : sym->next->len, sym->next->loc);
            if ((found = cc_overloadable_operator(s)))
                strarray_push(&overloads, (char *)found);
            continue;
        }
        if (tok->kind != TK_PUNCT && equal(tok->next, "(") &&
            (equal(tok, "operator") || cc_is_operator_bind(tok)) && tok->next->next->kind == TK_STR) {
            char *s = tok_lit(tok->next->next)->str;
            if (equal(tok->next->next->next, ")") &&
                cc_overloadable_operator(s)) {
                strarray_push(&overloads, s);
            } else {
                strarray_push(&spellings, s);
                first[(unsigned char)*s] = true;
            }
            cc_mark_unreadable_file(vm, tok);
            continue;
        }
        if ((tok->kind != TK_PUNCT && !may_use_word(prev, tok)) ||
            !first[(unsigned char)*tok->loc])
            continue;
        for (int i = 0; i < spellings.len; i++)
            if (*spellings.data[i] && match_spelling(tok, spellings.data[i])) {
                cc_mark_unreadable_file(vm, tok);
                break;
            }
    }
    free(spellings.data);
    free(overloads.data);
}

// ---------------------------------------------------------------------------
// Definitions
// ---------------------------------------------------------------------------

// The length of the C punctuator at the start of `s`.
static size_t c_punct_len(const char *s) {
    static const char *const multi[] = {
        "...", "<<=", ">>=", "==", "!=", "<=", ">=", "->", "+=", "-=", "*=",
        "/=",  "++",  "--",  "%=", "&=", "|=", "^=", "&&", "||", "<<", ">>",
    };
    for (size_t i = 0; i < sizeof multi / sizeof *multi; i++)
        if (strncmp(s, multi[i], strlen(multi[i])) == 0)
            return strlen(multi[i]);
    return 1;
}

static void check_spelling(VirtualMachine *vm, Token *tok, const char *s,
                           OperatorFixity fixity) {
    // Tokens that may follow an operand, and those that may start one.
    static const char *const after_operand[] = {
        "+",  "-",  "*",  "/",  "%",  "<<",  ">>",  "<",  ">",  "<=",
        ">=", "==", "!=", "&",  "^",  "|",   "&&",  "||", "=",  "+=",
        "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "^=", "|=", "?",
        ":",  ".",  "->", "++", "--", NULL};
    static const char *const prefix_ops[] = {"+",  "-",  "&",  "*",  "!",
                                             "~",  "++", "--", "&&", NULL};

    if (!*s)
        error_tok(vm, tok, "empty operator spelling");
    if (is_word(s)) {
        size_t len = strlen(s);
        for (const char *p = s; *p; p++)
            if (!isalnum((unsigned char)*p) && *p != '_')
                error_tok(vm, tok,
                          "operator \"%s\": a spelling is one word, or made "
                          "of the characters !%%&*+-./:<=>?^|~",
                          s);
        if (fixity != OP_PREFIX)
            error_tok(vm, tok, "operator \"%s\": a word can only be a prefix "
                               "operator",
                      s);
        if (is_keyword_name(s, (int)len))
            error_tok(vm, tok, "operator \"%s\" already has a meaning in C", s);
        return;
    }
    if (s[strspn(s, "!%&*+-./:<=>?^|~")])
        error_tok(vm, tok,
                  "operator \"%s\": a spelling is one word, or made of the "
                  "characters !%%&*+-./:<=>?^|~",
                  s);
    static const char *const banned[] = {"//", "/*", "<:", ":>",
                                         "<%", "%>", "%:"};
    for (size_t i = 0; i < sizeof banned / sizeof *banned; i++)
        if (strstr(s, banned[i]))
            error_tok(vm, tok, "operator \"%s\": '%s' is a comment or digraph",
                      s, banned[i]);

    size_t first    = c_punct_len(s);
    bool   rest_pre = true;
    for (const char *p = s + first; *p; p += c_punct_len(p))
        rest_pre &= in_list(p, c_punct_len(p), prefix_ops);

    bool is_c;
    if (fixity == OP_PREFIX)
        is_c = strcmp(s, "^") == 0 || strcmp(s, "^^") == 0 ||
               (in_list(s, first, prefix_ops) && rest_pre);
    else
        is_c = in_list(s, first, after_operand) && rest_pre;
    if (is_c)
        error_tok(vm, tok, "operator \"%s\" already has a meaning%s", s,
                  strcmp(s, "^^") ? " in C" : "");
}

static int c_level_of(VirtualMachine *vm, Token *tok) {
    if (tok->kind != TK_STR)
        error_tok(vm, tok, "expected a C operator in quotes");
    for (size_t i = 0; i < sizeof c_levels / sizeof *c_levels; i++)
        if (strcmp(tok_lit(tok)->str, c_levels[i].op) == 0)
            return c_levels[i].level;
    error_tok(vm, tok, "\"%s\" is not a C binary operator", tok_lit(tok)->str);
    return 0;
}

static bool is_c_level(int level) {
    for (size_t i = 0; i < sizeof c_levels / sizeof *c_levels; i++)
        if (c_levels[i].level == level)
            return true;
    return false;
}

// precedence = integer | ("above" | "below" | "same") "(" string ")"
static int parse_precedence(VirtualMachine *vm, Token **rest, Token *tok) {
    if (tok->kind == TK_PP_NUM || tok->kind == TK_NUM) {
        char *end;
        long  v = strtol(tok->loc, &end, 0);
        if (end != tok->loc + tok->len || v < 10 || v > 140)
            error_tok(vm, tok, "operator precedence must be from 10 to 140");
        *rest = tok->next;
        return (int)v;
    }
    int rel = equal(tok, "above")   ? 1
              : equal(tok, "below") ? -1
              : equal(tok, "same")  ? 0
                                    : 2;
    if (rel == 2)
        error_tok(vm, tok,
                  "expected a precedence: a number, above(), below() or "
                  "same()");
    Token *arg   = skip(vm, tok->next, "(");
    int    level = c_level_of(vm, arg);
    *rest        = skip(vm, arg->next, ")");
    if (!rel)
        return level;
    int i = 0;
    while (level_ladder[i] != level)
        i++;
    return (level + level_ladder[i - rel]) / 2;
}

static bool same_definition(const OperatorDef *a, const OperatorDef *b) {
    // A comptime splice parses the attribute from copied tokens, so the same
    // attribute is recognised by where it was written.
    bool same_site = a->tok->loc == b->tok->loc && a->tok->file == b->tok->file;
    return a->level == b->level && a->assoc == b->assoc &&
           a->callee == b->callee && a->macro == b->macro &&
           (a->fn == b->fn || (a->callee == OP_CALL_FUNCTION && same_site));
}

// Rejects a definition that disagrees with one already visible. Returns true
// when it only repeats one.
static bool check_conflicts(VirtualMachine *vm, Token *tok,
                            const OperatorDef *def) {
    Scope             *sc = vm->compiler.scope;
    const OperatorDef *d  = sc ? sc->operators : NULL;
    for (;;) {
        while (!d && sc) {
            if (vm->compiler.comptime.in_macro_mode &&
                sc == vm->compiler.comptime.macro_file_scope)
                sc = NULL;
            else
                sc = sc->next;
            d = sc ? sc->operators : NULL;
        }
        if (!d)
            return false;
        const OperatorDef *other = d;
        d                        = d->next;

        if (strcmp(other->spelling, def->spelling) == 0) {
            if (other->fixity == def->fixity) {
                if (same_definition(other, def))
                    return true;
                error_tok(vm, tok, "operator \"%s\" is already defined",
                          def->spelling);
            }
            if (other->fixity != OP_PREFIX && def->fixity != OP_PREFIX)
                error_tok(vm, tok,
                          "operator \"%s\" cannot be both infix and postfix",
                          def->spelling);
        }
        if (def->fixity == OP_INFIX && other->fixity == OP_INFIX &&
            other->level == def->level && other->assoc != def->assoc)
            error_tok(vm, tok,
                      "operator \"%s\" shares a precedence with \"%s\" but "
                      "not its associativity",
                      def->spelling, other->spelling);
    }
}

const char cc_operator_bind_text[] = "__cccc_operator_bind";

// The function <cccc/operators.h> defines for `<=>`.
#define THREEWAY_FUNCTION "__cccc_threeway"

bool cc_operators_included(VirtualMachine *vm) {
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        if (!strcmp(m->name, THREEWAY_FUNCTION))
            return true;
    return false;
}

static bool is_threeway(const char *s) { return !strcmp(s, "<=>"); }

static bool is_compound_assign(const char *s) {
    size_t len = strlen(s);
    return len > 1 && s[len - 1] == '=' && c_punct_len(s) == len;
}

// Whether `s` is an operator of C that has no function of its own.
static bool is_c_operator(const char *s) {
    static const char *const others[] = {"&&", "||", ",", "->", ".",  "=",
                                         "?:", "()", "++", "--"};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++)
        if (!strcmp(s, others[i]))
            return true;
    return false;
}

// c-operator | spelling "," fixity ["," precedence ["," associativity]], up to
// the ")"
static OperatorDef *parse_spec(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *str = tok;
    if (str->kind != TK_STR)
        error_tok(vm, str, "expected the operator's spelling in quotes");
    if (!cc_operators_included(vm))
        error_tok(vm, str,
                  "defining an operator needs #include <cccc/operators.h>");

    OperatorDef *def = arena_alloc(&vm->compiler.parser_arena, sizeof *def);
    memset(def, 0, sizeof *def);
    def->spelling = arena_strdup(vm, tok_lit(str)->str);
    def->tok      = str;

    def->overloads = cc_overloadable_operator(def->spelling);
    if (!equal(str->next, ",")) {
        if (!def->overloads)
            error_tok(vm, str, "operator \"%s\" %s", def->spelling,
                      is_compound_assign(def->spelling)
                          ? "cannot be overloaded; it uses the function of the "
                            "operator before its ="
                      : is_c_operator(def->spelling)
                          ? "cannot be overloaded"
                          : "is not one of C's; a new spelling takes infix, "
                            "prefix or postfix after it");
        *rest = str->next;
        return def;
    }

    Token *t = str->next->next;
    if (def->overloads && !is_threeway(def->spelling))
        error_tok(vm, str,
                  "operator \"%s\" already has a meaning in C; to define it "
                  "for a struct, write operator(\"%s\")",
                  def->spelling, def->spelling);
    def->overloads = NULL;
    if (equal(t, "infix"))
        def->fixity = OP_INFIX;
    else if (equal(t, "prefix"))
        def->fixity = OP_PREFIX;
    else if (equal(t, "postfix"))
        def->fixity = OP_POSTFIX;
    else
        error_tok(vm, t, "expected infix, prefix or postfix");
    check_spelling(vm, str, def->spelling, def->fixity);
    t = t->next;

    if (def->fixity == OP_INFIX) {
        t          = skip(vm, t, ",");
        def->level = parse_precedence(vm, &t, t);
        if (equal(t, ",")) {
            t = t->next;
            if (equal(t, "left"))
                def->assoc = OP_LEFT;
            else if (equal(t, "right"))
                def->assoc = OP_RIGHT;
            else if (equal(t, "none"))
                def->assoc = OP_NONASSOC;
            else
                error_tok(vm, t, "expected left, right or none");
            if (def->assoc != OP_LEFT && is_c_level(def->level))
                error_tok(vm, t,
                          "an operator joining a C precedence level is left "
                          "associative");
            t = t->next;
        }
    } else if (equal(t, ",")) {
        error_tok(vm, t,
                  "a %s operator takes no precedence or associativity",
                  def->fixity == OP_PREFIX ? "prefix" : "postfix");
    }
    *rest = t;
    return def;
}

static void check_arity(VirtualMachine *vm, const OperatorDef *def, int params,
                        bool variadic) {
    int want = def->fixity == OP_INFIX ? 2 : 1;
    if (variadic || params != want)
        error_tok(vm, def->tok, "operator \"%s\" needs a function of %d "
                                "parameter%s",
                  def->spelling, want, want == 1 ? "" : "s");
}

static void add_definition(VirtualMachine *vm, OperatorDef *def) {
    if (check_conflicts(vm, def->tok, def))
        return;
    def->next                     = vm->compiler.scope->operators;
    vm->compiler.scope->operators = def;
    vm->compiler.operator_first[(unsigned char)def->spelling[0]] = true;
}

Token *cc_parse_operator_attr(VirtualMachine *vm, Token *tok,
                              const AttrSite *site, VarAttr *attr) {
    OperatorDef *def = parse_spec(vm, &tok, skip(vm, tok, "("));
    def->tok         = site->attr_tok;
    def->pending     = vm->compiler.operator_attrs;
    vm->compiler.operator_attrs = def;
    if (attr) {
        def->attr_next  = attr->operators;
        attr->operators = def;
    }
    return skip(vm, tok, ")");
}

void cc_bind_operators(VirtualMachine *vm, Obj *fn, VarAttr *attr) {
    for (OperatorDef *def = attr->operators; def; def = def->attr_next) {
        if (vm->compiler.current_fn)
            error_tok(vm, def->tok,
                      "[[cccc::operator]] is only allowed at file scope");
        def->bound = true;
        if (def->overloads) {
            cc_bind_overload(vm, fn, def->overloads, fn->tok ? fn->tok : def->tok);
            continue;
        }
        int params = 0;
        for (Type *p = fn->ty->params; p; p = p->next)
            params++;
        check_arity(vm, def, params, fn->ty->is_variadic);

        OperatorDef *bound = arena_alloc(&vm->compiler.parser_arena,
                                         sizeof *bound);
        *bound             = *def;
        bound->callee      = OP_CALL_FUNCTION;
        bound->fn          = fn;
        add_definition(vm, bound);
    }
}

void cc_check_operator_attrs(VirtualMachine *vm, OperatorDef *since) {
    for (OperatorDef *d = vm->compiler.operator_attrs; d != since;
         d              = d->pending)
        if (!d->bound)
            error_tok(vm, d->tok,
                      "[[cccc::operator]] belongs on a function declaration: "
                      "write it on the function it calls");
    vm->compiler.operator_attrs = since;
}

bool cc_is_operator_bind(Token *tok) {
    return tok->loc == cc_operator_bind_text;
}

// <marker> "(" spec ")" function ";"
Token *cc_parse_operator_bind(VirtualMachine *vm, Token *tok) {
    tok              = skip(vm, tok->next, "(");
    OperatorDef *def = parse_spec(vm, &tok, tok);
    tok              = skip(vm, tok, ")");
    Token *name      = tok;
    tok              = skip(vm, name->next, ";");

    // The comptime program does not call comptime functions as operators.
    if (vm->compiler.comptime.in_macro_mode || vm->compiler.comptime.comptime_splice_active)
        return tok;
    MacroFn *pm = find_macro_fn(vm, name);
    if (!pm)
        error_tok(vm, name, "operator function '%.*s' is not declared",
                  name->len, name->loc);
    if (def->overloads)
        error_tok(vm, def->tok,
                  "operator \"%s\" is overloaded by ordinary functions, not "
                  "comptime ones",
                  def->overloads);
    check_arity(vm, def, pm->fixed_param_count, pm->is_variadic);
    def->callee = OP_CALL_MACRO;
    def->macro  = pm;
    add_definition(vm, def);
    arena_strarray_push(vm, &vm->compiler.comptime_operators,
                        (char *)def->spelling);
    return tok;
}

// ---------------------------------------------------------------------------
// Uses
// ---------------------------------------------------------------------------

Node *cc_new_operator_call(VirtualMachine *vm, Obj *fn, Node *args,
                           Token *tok) {
    mark_function_referenced(vm, fn);
    fn->is_used  = true;
    Node *callee = new_var_node(vm, fn, tok);
    add_type(vm, callee);
    Type *ty = call_fn_type(callee);

    CallCheck cc;
    call_check_begin(&cc, ty);
    Node  head = {};
    Node *cur  = &head;
    for (Node *arg = args, *next; arg; arg = next) {
        next      = arg->next;
        arg->next = NULL;
        add_type(vm, arg);
        Node *checked = call_check_arg(vm, &cc, arg, tok);
        if (checked)
            cur = cur->next = checked;
    }
    call_check_end(vm, &cc, tok, cur);
    return call_finish(vm, callee, ty, head.next, tok, cc.deferred, true);
}

// The expression a use of `def` stands for. `rhs` is NULL for a prefix or
// postfix operator.
Node *cc_operator_use(VirtualMachine *vm, const OperatorDef *def, Node *lhs,
                      Node *rhs, Token *tok) {
    lhs->next = rhs;
    if (rhs)
        rhs->next = NULL;
    int argc = rhs ? 2 : 1;

    switch (def->callee) {
        case OP_CALL_FUNCTION:
            return cc_new_operator_call(vm, def->fn, lhs, tok);
        case OP_CALL_MACRO:
            add_type(vm, lhs);
            if (rhs)
                add_type(vm, rhs);
            if (is_threeway(def->spelling)) {
                Node *made = cc_overloaded_binary(vm, "<=>", lhs, rhs, tok);
                if (made)
                    return made;
                if (!is_dependent(lhs->ty) && !is_dependent(rhs->ty) &&
                    (is_struct_or_union(lhs->ty) ||
                     is_struct_or_union(rhs->ty)))
                    error_tok(vm, tok, "invalid operands to <=>");
                lhs->next = rhs;
            }
            cc_check_macro_arity(vm, def->macro, tok, argc);
            return cc_new_macro_call(vm, def->macro, tok, lhs, argc);
    }
    error_tok(vm, tok, "invalid use of operator \"%s\"", def->spelling);
    return NULL;
}
