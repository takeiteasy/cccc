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

// The token after `s` when adjacent punctuators from `tok` spell it.
static Token *match_spelling(Token *tok, const char *s) {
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

// The longest operator of `fixity` spelled at `tok`.
const OperatorDef *cc_operator_at(VirtualMachine *vm, Token *tok,
                                  OperatorFixity fixity, Token **rest) {
    if (tok->kind != TK_PUNCT)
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

    if (best && rest)
        *rest = best_end;
    return best;
}

// Marks the files that define or use an operator, which the host compiler
// cannot read. Before the parse, as mark_struct_function_files.
void cc_mark_operator_files(VirtualMachine *vm, Token *tok) {
    if (vm->compiler.comptime.in_macro_mode)
        return;
    StringArray spellings = {};
    bool        first[256] = {};
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if ((equal(tok, "operator") || cc_is_operator_bind(tok)) &&
            equal(tok->next, "(") && tok->next->next->kind == TK_STR) {
            char *s = tok_lit(tok->next->next)->str;
            strarray_push(&spellings, s);
            first[(unsigned char)*s] = true;
            cc_mark_unreadable_file(vm, tok);
            continue;
        }
        if (tok->kind != TK_PUNCT || !first[(unsigned char)*tok->loc])
            continue;
        for (int i = 0; i < spellings.len; i++)
            if (*spellings.data[i] && match_spelling(tok, spellings.data[i])) {
                cc_mark_unreadable_file(vm, tok);
                break;
            }
    }
    free(spellings.data);
}

// ---------------------------------------------------------------------------
// Definitions
// ---------------------------------------------------------------------------

static bool in_list(const char *s, size_t len, const char *const *list) {
    for (; *list; list++)
        if (strlen(*list) == len && strncmp(s, *list, len) == 0)
            return true;
    return false;
}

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
    if (s[strspn(s, "!%&*+-./:<=>?^|~")])
        error_tok(vm, tok,
                  "operator \"%s\": a spelling is made of the characters "
                  "!%%&*+-./:<=>?^|~",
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
        is_c = strcmp(s, "^") == 0 ||
               (in_list(s, first, prefix_ops) && rest_pre);
    else
        is_c = in_list(s, first, after_operand) && rest_pre;
    if (is_c)
        error_tok(vm, tok, "operator \"%s\" already has a meaning in C", s);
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

// spelling "," fixity ["," precedence ["," associativity]], up to the ")"
static OperatorDef *parse_spec(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *str = tok;
    if (str->kind != TK_STR)
        error_tok(vm, str, "expected the operator's spelling in quotes");

    OperatorDef *def = arena_alloc(&vm->compiler.parser_arena, sizeof *def);
    memset(def, 0, sizeof *def);
    def->spelling = arena_strdup(vm, tok_lit(str)->str);
    def->tok      = str;

    Token *t = skip(vm, str->next, ",");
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
        int params = 0;
        for (Type *p = fn->ty->params; p; p = p->next)
            params++;
        check_arity(vm, def, params, fn->ty->is_variadic);

        OperatorDef *bound = arena_alloc(&vm->compiler.parser_arena,
                                         sizeof *bound);
        *bound             = *def;
        bound->callee      = OP_CALL_FUNCTION;
        bound->fn          = fn;
        def->bound         = true;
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
    check_arity(vm, def, pm->fixed_param_count, pm->is_variadic);
    def->callee = OP_CALL_MACRO;
    def->macro  = pm;
    add_definition(vm, def);
    return tok;
}

// The builtin named at the end of `[[...]] <builtin> ;`, or NULL.
static Token *bound_builtin(Token *tok) {
    if (!equal(tok, "[") || !equal(tok->next, "["))
        return NULL;
    Token *t = tok->next->next;
    while (t->kind != TK_EOF && !(equal(t, "]") && equal(t->next, "]")))
        t = t->next;
    if (t->kind == TK_EOF)
        return NULL;
    t = t->next->next;
    return (equal(t, "__cccc_compare") || equal(t, "__cccc_reflect")) &&
                   equal(t->next, ";")
               ? t
               : NULL;
}

bool cc_is_builtin_operator_bind(Token *tok) {
    return bound_builtin(tok) != NULL;
}

// "[[" "cccc" "::" "operator" "(" spec ")" "]]" builtin ";"
Token *cc_parse_builtin_operator_bind(VirtualMachine *vm, Token *tok) {
    Token *name = bound_builtin(tok);
    Token *t    = tok->next->next;
    bool   ours = equal(t, "cccc");
    for (t = t->next; equal(t, ":"); t = t->next)
        ;
    if (!ours || !equal(t, "operator"))
        error_tok(vm, tok->next->next,
                  "'%.*s' takes only [[cccc::operator(...)]]", name->len,
                  name->loc);
    OperatorDef *def = parse_spec(vm, &t, skip(vm, t->next, "("));
    t                = skip(vm, skip(vm, skip(vm, t, ")"), "]"), "]");
    if (t != name)
        error_tok(vm, t, "expected '%.*s'", name->len, name->loc);

    bool compare = equal(name, "__cccc_compare");
    if (def->fixity != (compare ? OP_INFIX : OP_PREFIX))
        error_tok(vm, def->tok, "operator \"%s\": %.*s can only be %s",
                  def->spelling, name->len, name->loc,
                  compare ? "infix" : "a prefix operator");
    def->callee = compare ? OP_CALL_COMPARE : OP_CALL_REFLECT;
    add_definition(vm, def);
    return name->next->next;
}

// ---------------------------------------------------------------------------
// Uses
// ---------------------------------------------------------------------------

// -1, 0 or 1 as `lhs` is below, equal to or above `rhs`.
static Node *new_threeway(VirtualMachine *vm, const char *op, Node *lhs,
                          Node *rhs, Token *tok) {
    add_type(vm, lhs);
    add_type(vm, rhs);
    cc_reject_dependent(vm, lhs);
    cc_reject_dependent(vm, rhs);
    Type *lt_ty = lhs->ty->kind == TY_ARRAY ? pointer_to(vm, lhs->ty->base)
                                            : lhs->ty;
    Type *rt_ty = rhs->ty->kind == TY_ARRAY ? pointer_to(vm, rhs->ty->base)
                                            : rhs->ty;
    if (!(is_numeric(lt_ty) || lt_ty->kind == TY_PTR) ||
        !(is_numeric(rt_ty) || rt_ty->kind == TY_PTR))
        error_tok(vm, tok, "invalid operands to %s", op);

    // Constant operands have no side effects, so each may be written twice and
    // the result stays a constant expression.
    Node *set = NULL;
    if (!is_const_expr(vm, lhs) || !is_const_expr(vm, rhs)) {
        if (!vm->compiler.current_fn)
            error_tok(vm, tok,
                      "operands of %s at file scope must be constant", op);
        Obj *a = new_lvar(vm, "", 0, unqualified(vm, lt_ty));
        Obj *b = new_lvar(vm, "", 0, unqualified(vm, rt_ty));
        set    = new_binary(
            vm, ND_COMMA,
            new_binary(vm, ND_ASSIGN, new_var_node(vm, a, tok), lhs, tok),
            new_binary(vm, ND_ASSIGN, new_var_node(vm, b, tok), rhs, tok), tok);
        lhs = new_var_node(vm, a, tok);
        rhs = new_var_node(vm, b, tok);
    }

    Node *gt   = new_comparison(vm, op, ND_LT, true, lhs, rhs, tok);
    Node *lt   = new_comparison(vm, op, ND_LT, false, lhs, rhs, tok);
    Node *sign = new_binary(vm, ND_SUB, gt, lt, tok);
    return set ? new_binary(vm, ND_COMMA, set, sign, tok) : sign;
}

static Node *new_operator_call(VirtualMachine *vm, Obj *fn, Node *args,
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
// postfix operator; a __cccc_reflect use is built by the parser.
Node *cc_operator_use(VirtualMachine *vm, const OperatorDef *def, Node *lhs,
                      Node *rhs, Token *tok) {
    lhs->next = rhs;
    if (rhs)
        rhs->next = NULL;
    int argc = rhs ? 2 : 1;

    switch (def->callee) {
        case OP_CALL_COMPARE:
            lhs->next = NULL;
            return new_threeway(vm, def->spelling, lhs, rhs, tok);
        case OP_CALL_FUNCTION:
            return new_operator_call(vm, def->fn, lhs, tok);
        case OP_CALL_MACRO:
            cc_check_macro_arity(vm, def->macro, tok, argc);
            return cc_new_macro_call(vm, def->macro, tok, lhs, argc);
        case OP_CALL_REFLECT:
            break;
    }
    error_tok(vm, tok, "invalid use of operator \"%s\"", def->spelling);
    return NULL;
}
