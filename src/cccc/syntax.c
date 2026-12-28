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

// The comptime token API (Tokenize, cursors, token quotes) and the pre-parse
// pass that expands syntax macros and readers.

#include "parse_internal.h"
#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "tooling.h"
#include "tooling.h"

#define CCCC_REFLECTION_PROTOTYPES_ONLY
#define __CCCC_TAG(n) n
#include "../include/cccc/reflection.h"
#include "comptime_policy.h"

typedef enum {
    PAT_LITERAL,
    PAT_TREE, // $x
    PAT_IDENT,
    PAT_INT,
    PAT_FLOAT,
    PAT_STRING,
    PAT_CONST,
    PAT_LIST,
    PAT_ARRAY,
    PAT_BLOCK,
    PAT_REST, // $x...
    PAT_EXPR,
    PAT_GROUP, // $( ... )
} PatKind;

typedef struct PatStep PatStep;
struct PatStep {
    PatKind kind;
    char   *text;    // the literal, or the capture's name
    int     capture; // its index

    // A group
    PatStep *body;
    int      count;
    char     op;          // '*', '+' or '?'
    char    *sep;         // NULL: none
    int      first, last; // the captures in it

    // The literals that end `$x...`, `$x:expr` or a group's rounds
    const char **stops;
    int          num_stops;
};

struct SyntaxPattern {
    PatStep *steps;
    int      count;
    struct {
        char *name;
        int   depth; // repetitions around it
    } *captures;
    int num_captures;
};

struct TokenSeq {
    void **items; // Token *, or TokenSeq * when `nested`
    int    len, cap;
    bool   nested;
};

struct TokCursor {
    Token *pos;
    Token *last; // last token taken, for errors at the end of a list
    int    taken; // how many
};

// What a line pragma handler asked of the regions after it, in order.
typedef struct RegionOp {
    enum { REGION_SET, REGION_PUSH, REGION_POP } kind;
    const char      *name;
    bool             on;
    Token           *site; // of a pushed value, its pragma
    struct RegionOp *next;
} RegionOp;

// One run of one syntax macro case, reader or pragma handler.
struct SyntaxAttempt {
    bool        line_pragma; // the case is a line pragma's handler
    Token      *block_begin; // the `begin` of the block pragma it handles
    RegionOp   *region_ops, **region_tail;
    bool        fatal; // a failed expect is an error, not a non-match
    // comptime_depth the case itself runs at; -1 while the host matches a
    // pattern
    int         depth;
    const void *callback; // and the guest callback it was started in, if any
    TokCursor  *cursor;
    bool        failed;
    Token      *fail_pos; // how far `cursor` got
    Token      *fail_tok;
    const char *message;
    // What the matcher would have taken where it got furthest
    const char *misses[8];
    int         num_misses, missed_at;
    const char *hint; // for a miss at hint_at
    int         hint_at;
    Token       hoisted; // head of the TokToplevel tokens
    Token      *hoisted_tail;
};

// These tokens skip the preprocessor, so the tokenizer's marks are final.
static Token *reject_deferred_errors(VirtualMachine *vm, Token *tok) {
    for (Token *t = tok; t->kind != TK_EOF; t = t->next)
        cc_report_deferred(vm, t);
    return tok;
}

static const char *closer_of(Token *tok) {
    if (equal(tok, "("))
        return ")";
    if (equal(tok, "["))
        return "]";
    if (equal(tok, "{"))
        return "}";
    return NULL;
}

static bool is_closer(Token *tok) {
    return equal(tok, ")") || equal(tok, "]") || equal(tok, "}");
}

// Spelled `text`, either as written or as the punctuator a digraph stands for.
static bool spelled(Token *tok, const char *text) {
    return equal(tok, text) || ((size_t)tok->len == strlen(text) &&
                                memcmp(tok->loc, text, tok->len) == 0);
}

// The token after the tree that starts at tok.
static Token *tree_end(VirtualMachine *vm, Token *tok) {
    const char *close = closer_of(tok);
    if (!close)
        return tok->next;
    Token *t = tok->next;
    while (t->kind != TK_EOF && !is_closer(t))
        t = tree_end(vm, t);
    if (!equal(t, close))
        error_tok(vm, tok, "unclosed '%.*s'", tok->len, tok->loc);
    return t->next;
}

static Token *copy_token_onto(VirtualMachine *vm, Token *cur, Token *tok) {
    Token *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, copy, tok);
    return cur->next = copy;
}

// Ends the list built after `head` with an EOF; NULL if it is empty.
static Token *finish_list(VirtualMachine *vm, Token *head, Token *cur) {
    if (cur == head)
        return NULL;

    Token *eof = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, eof, cur);
    eof->kind              = TK_EOF;
    eof->loc              += eof->len;
    eof->len               = 0;
    eof->lit               = NULL;
    eof->at_bol            = false;
    eof->has_space         = false;
    eof->next              = NULL;
    cur->next              = eof;

    head->next->at_bol     = false;
    head->next->has_space  = false;
    return head->next;
}

// [from, to) as a list of its own.
static Token *copy_range(VirtualMachine *vm, Token *from, Token *to) {
    Token  head = {0};
    Token *cur  = &head;
    for (Token *t = from; t != to; t = t->next)
        cur = copy_token_onto(vm, cur, t);
    return finish_list(vm, &head, cur);
}

// The word `text`, placed where `at` is.
static Token *renamed_token(VirtualMachine *vm, Token *at, const char *text) {
    Token *t = tokenize_string(vm, "<rename>", arena_strdup(vm, text));
    convert_pp_tokens(vm, t);
    t->file                        = at->file;
    t->filename                    = at->filename;
    t->line_no                     = at->line_no;
    t->col_no                      = at->col_no;
    t->state                       = at->state;
    tok_rare_mut(vm, t)->src_site  = at;
    return t;
}

static bool is_identifier_text(const char *s) {
    if (!isalpha((unsigned char)*s) && *s != '_')
        return false;
    while (isalnum((unsigned char)*s) || *s == '_')
        s++;
    return !*s;
}

Token *cc_one_token_list(VirtualMachine *vm, Token *tok) {
    return tok ? copy_range(vm, tok, tok->next) : NULL;
}

// An error with no token of its own points at the macro call.
static noreturn void fail(VirtualMachine *vm, Token *tok, const char *message) {
    if (!tok && vm->compiler.comptime.macro_call_tok)
        tok = cc_comptime_site_tok(vm);
    if (tok)
        error_tok(vm, tok, "%s", message);
    error("%s", message);
}

static TokCursor *check_cursor(TokCursor *c) {
    if (!c)
        fail(__builtin_current_vm, NULL, "TokCursor is NULL");
    return c;
}

static bool at_end(TokCursor *c) {
    return !c->pos || c->pos->kind == TK_EOF || is_closer(c->pos);
}

static noreturn void cursor_error(VirtualMachine *vm, TokCursor *c,
                                  const char *message) {
    fail(vm, c->pos && c->pos->kind != TK_EOF ? c->pos : c->last, message);
}

static void note_failure(struct SyntaxAttempt *a, TokCursor *c) {
    a->fail_pos = a->cursor->pos;
    a->fail_tok = c->pos && c->pos->kind != TK_EOF ? c->pos : c->last;
}

// The pattern matcher wanted `what` here, and may still go on without it.
static void note_miss(struct SyntaxAttempt *a, TokCursor *c,
                      const char *what) {
    if (a->num_misses && c->taken < a->missed_at)
        return;
    if (!a->num_misses || c->taken > a->missed_at) {
        a->num_misses = 0;
        a->missed_at  = c->taken;
        note_failure(a, c);
    }
    for (int i = 0; i < a->num_misses; i++)
        if (!strcmp(a->misses[i], what))
            return;
    if (a->num_misses < (int)(sizeof a->misses / sizeof a->misses[0]))
        a->misses[a->num_misses++] = what;
}

// "a", "a or b", "a, b or c"
static const char *any_of(VirtualMachine *vm, const char *const *list, int n) {
    const char *out = list[0];
    for (int i = 1; i < n; i++)
        out = arena_format(vm, "%s%s%s", out, i + 1 < n ? ", " : " or ",
                           list[i]);
    return out;
}

// Inside a syntax macro case a failed expect ends the run as a non-match;
// anywhere else it is an error. The pattern matcher checks `failed` itself.
static Token *expected(VirtualMachine *vm, TokCursor *c, const char *what) {
    struct SyntaxAttempt *a = cc_tooling(vm)->syntax_try;
    if (a && a->depth < 0) {
        a->failed = true;
        note_miss(a, c, what);
        return NULL;
    }
    const char *message = arena_format(vm, "expected %s", what);
    // Stopping the VM only unwinds the innermost run.
    if (!a || a->fatal || vm->comptime_depth != a->depth ||
        cc_callback_frame() != a->callback)
        cursor_error(vm, c, message);
    a->failed  = true;
    a->message = message;
    note_failure(a, c);
    vm->pc = CCCC_INVALID_PC;
    return NULL;
}

static void advance(TokCursor *c, Token *end) {
    while (c->pos != end) {
        c->last = c->pos;
        c->pos  = c->pos->next;
        c->taken++;
    }
}

// Takes [c->pos, end) and returns a copy of it.
static Token *take(VirtualMachine *vm, TokCursor *c, Token *end) {
    Token *copy = copy_range(vm, c->pos, end);
    advance(c, end);
    return copy;
}

static int classify(Token *tok) {
    if (!tok)
        return TOKEN_EOF;
    switch (tok->kind) {
        case TK_EOF:
            return TOKEN_EOF;
        case TK_STR:
            return TOKEN_STR;
        case TK_RAW:
            return TOKEN_RAW;
        case TK_PP_NUM:
            return TOKEN_NUM;
        case TK_NUM: // also character constants, and `true`/`false`
            if (is_keyword_name(tok->loc, tok->len))
                return TOKEN_KEYWORD;
            if (!isdigit((unsigned char)tok->loc[0]) &&
                memchr(tok->loc, '\'', tok->len))
                return TOKEN_CHAR;
            return TOKEN_NUM;
        case TK_IDENT:
        case TK_KEYWORD:
            return is_keyword_name(tok->loc, tok->len) ? TOKEN_KEYWORD
                                                       : TOKEN_IDENT;
        default:
            return TOKEN_PUNCT;
    }
}

static Token *expect_ident(VirtualMachine *vm, TokCursor *c) {
    if (classify(c->pos) != TOKEN_IDENT)
        return expected(vm, c, "an identifier");
    return take(vm, c, c->pos->next);
}

// Takes the one token spelled `text`; a bracket moves into or out of its group.
static Token *expect_token(VirtualMachine *vm, TokCursor *c,
                           const char *text) {
    if (!c->pos || c->pos->kind == TK_EOF || !spelled(c->pos, text))
        return expected(vm, c, arena_format(vm, "'%s'", text));
    if (closer_of(c->pos))
        tree_end(vm, c->pos); // only a closed group can be entered
    return take(vm, c, c->pos->next);
}

static Token *expect_group(VirtualMachine *vm, TokCursor *c,
                           const char *open) {
    if (!c->pos || !closer_of(c->pos) || !equal(c->pos, open))
        return expected(vm, c, arena_format(vm, "'%s'", open));
    return take(vm, c, tree_end(vm, c->pos));
}

static const char *spelled_any(Token *tok, const char *const *texts, int n) {
    for (int i = 0; tok && tok->kind != TK_EOF && i < n; i++)
        if (spelled(tok, texts[i]))
            return texts[i];
    return NULL;
}

// The trees before one of `stops` at depth 0, at least one. With `expr`, a ','
// or ';' is not part of the run and a ':' that closes a '?' does not end it.
static Token *take_until(VirtualMachine *vm, TokCursor *c,
                         const char *const *stops, int num_stops, bool expr) {
    Token      *t       = c->pos;
    int         ternary = 0;
    const char *found   = NULL;
    while (t && t->kind != TK_EOF) {
        found = ternary && equal(t, ":") ? NULL
                                         : spelled_any(t, stops, num_stops);
        if (found)
            break;
        if (is_closer(t) || (expr && (equal(t, ",") || equal(t, ";"))))
            break;
        if (expr && equal(t, "?"))
            ternary++;
        else if (ternary && equal(t, ":"))
            ternary--;
        t = tree_end(vm, t);
    }
    if (found && t != c->pos)
        return take(vm, c, t);
    advance(c, t); // report where the run ended
    if (found)
        return expected(vm, c, arena_format(vm, "tokens before '%s'", found));
    const char **quoted = arena_alloc(&vm->compiler.parser_arena,
                                      num_stops * sizeof(*quoted));
    for (int i = 0; i < num_stops; i++)
        quoted[i] = arena_format(vm, "'%s'", stops[i]);
    return expected(vm, c, any_of(vm, quoted, num_stops));
}

CC_BUILTIN(__builtin_tok_tokenize, 1);
Token *__builtin_tok_tokenize(const char *src) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !src)
        return NULL;
    Token *tok =
        reject_deferred_errors(vm, tokenize_string(vm, "<cccc Tokenize>", src));
    for (Token *t = tok; t->kind != TK_EOF; t = t->next)
        if (t->at_bol && equal(t, "#"))
            error_tok(vm, t, "Tokenize: directives are not allowed");
    return tok->kind == TK_EOF ? NULL : tok;
}

CC_BUILTIN(__builtin_tok_open, 1);
TokCursor *__builtin_tok_open(Token *tokens) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    TokCursor *c = arena_alloc(&vm->compiler.parser_arena, sizeof(TokCursor));
    *c           = (TokCursor){.pos = tokens};
    return c;
}

CC_BUILTIN(__builtin_tok_peek, 1);
Token *__builtin_tok_peek(TokCursor *c) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || at_end(check_cursor(c)))
        return NULL;
    return copy_range(vm, c->pos, tree_end(vm, c->pos));
}

CC_BUILTIN(__builtin_tok_next, 1);
Token *__builtin_tok_next(TokCursor *c) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || at_end(check_cursor(c)))
        return NULL;
    return take(vm, c, tree_end(vm, c->pos));
}

CC_BUILTIN(__builtin_tok_expect_ident, 1);
Token *__builtin_tok_expect_ident(TokCursor *c) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm ? expect_ident(vm, check_cursor(c)) : NULL;
}

CC_BUILTIN(__builtin_tok_expect_punct, 2);
Token *__builtin_tok_expect_punct(TokCursor *c, const char *punct) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !punct)
        return NULL;
    if (classify(check_cursor(c)->pos) != TOKEN_PUNCT ||
        !spelled(c->pos, punct))
        return expected(vm, c, arena_format(vm, "'%s'", punct));
    return expect_token(vm, c, punct);
}

CC_BUILTIN(__builtin_tok_expect_group, 2);
Token *__builtin_tok_expect_group(TokCursor *c, const char *open) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm && open ? expect_group(vm, check_cursor(c), open) : NULL;
}

CC_BUILTIN(__builtin_tok_until, 2);
Token *__builtin_tok_until(TokCursor *c, const char *stop) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm && stop ? take_until(vm, check_cursor(c), &stop, 1, false) : NULL;
}

CC_BUILTIN(__builtin_tok_expect_expr, 2);
Token *__builtin_tok_expect_expr(TokCursor *c, const char *stop) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm && stop ? take_until(vm, check_cursor(c), &stop, 1, true) : NULL;
}

CC_BUILTIN(__builtin_tok_expect_type, 1);
Type *__builtin_tok_expect_type(TokCursor *c) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    if (at_end(check_cursor(c)) || !is_typename(vm, c->pos)) {
        expected(vm, c, "a type");
        return NULL;
    }
    Token *end = NULL;
    Type  *ty  = typename(vm, &end, c->pos);
    advance(c, end);
    return ty;
}

CC_BUILTIN(__builtin_tok_rest, 1);
Token *__builtin_tok_rest(TokCursor *c) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    check_cursor(c);
    Token *end = c->pos;
    while (end && end->kind != TK_EOF && !is_closer(end))
        end = tree_end(vm, end);
    return take(vm, c, end);
}

static void check_region_name(VirtualMachine *vm, const char *name) {
    if (!name || !*name || strchr(name, ' '))
        error("a region name is one word");
}

CC_BUILTIN(__builtin_tok_mark_region, 3);
Token *__builtin_tok_mark_region(Token *tokens, const char *name, int on) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !tokens)
        return tokens;
    check_region_name(vm, name);
    Token head = {0}, *cur = &head;
    for (Token *t = tokens; t->kind != TK_EOF; t = t->next)
        cur = copy_token_onto(vm, cur, t);
    Token *out = finish_list(vm, &head, cur);
    if (!out)
        return tokens;
    struct SyntaxAttempt *a = cc_tooling(vm)->syntax_try;
    cc_region_stamp(vm, out, NULL, arena_strdup(vm, name), on,
                    cc_region_id(out, name), NULL,
                    a ? a->block_begin : NULL);
    cccc_comptime_handle_add(vm, out, CC_H_TOKEN);
    return out;
}

static void add_region_op(int kind, const char *name, bool on) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    check_region_name(vm, name);
    struct SyntaxAttempt *a = cc_tooling(vm)->syntax_try;
    if (!a || !a->line_pragma)
        error("a region can only be changed from a line pragma handler");
    RegionOp *op = arena_alloc(&vm->compiler.parser_arena, sizeof(*op));
    *op = (RegionOp){.kind = kind, .name = arena_strdup(vm, name), .on = on};
    *a->region_tail = op;
    a->region_tail  = &op->next;
}

CC_BUILTIN(__builtin_region_set, 2);
void __builtin_region_set(const char *name, int on) {
    add_region_op(REGION_SET, name, on);
}

CC_BUILTIN(__builtin_region_push, 1);
void __builtin_region_push(const char *name) {
    add_region_op(REGION_PUSH, name, false);
}

CC_BUILTIN(__builtin_region_pop, 1);
void __builtin_region_pop(const char *name) {
    add_region_op(REGION_POP, name, false);
}

CC_BUILTIN(__builtin_tok_at_end, 1);
bool __builtin_tok_at_end(TokCursor *c) {
    return at_end(check_cursor(c));
}

CC_BUILTIN(__builtin_tok_error, 2);
void __builtin_tok_error(TokCursor *c, const char *message) {
    VirtualMachine *vm = __builtin_current_vm;
    if (vm)
        cursor_error(vm, check_cursor(c), message ? message : "TokError");
}

CC_BUILTIN_CSTR(__builtin_tok_text, 1);
const char *__builtin_tok_text(Token *tokens) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !tokens || tokens->kind == TK_EOF)
        return NULL;
    return arena_format(vm, "%.*s", tokens->len, tokens->loc);
}

CC_BUILTIN(__builtin_tok_kind, 1);
int __builtin_tok_kind(Token *tokens) {
    return classify(tokens);
}

CC_BUILTIN(__builtin_tok_is, 2);
bool __builtin_tok_is(Token *tokens, const char *text) {
    return tokens && text && spelled(tokens, text);
}

// --- Token quotes ------------------------------------------------------------
// A bare `...` in comptime code becomes a __builtin_tok_quote call holding the
// template, with each ${expr} blanked, and the expressions to insert there.

typedef struct {
    int start, end; // the `${...}` in the template body
} Hole;

// `$( ... ),*` in the template body
typedef struct {
    int         start, close, end; // of the `$(`, the `)` and the whole
    int         parent; // the group around it, or -1
    int         parens; // brackets open in it while it is read
    char        op;     // '*', '+' or '?'
    const char *sep;    // "": none
} Group;

typedef struct {
    char   *text; // the bodies, unescaped and joined by newlines
    char  **src;  // where each byte of `text` is written
    Token **from; // the piece it is in
    Hole   *holes;
    int     len, num_holes, cap_holes;
    Group  *groups;
    int     num_groups, cap_groups;
} Quote;

struct Reader {
    Token *call;
    Quote  map; // the text, and where each of its bytes is written
};

// A token diagnostics can point at for the byte written at `at` in `piece`.
static Token *quote_site(VirtualMachine *vm, Token *piece, char *at) {
    if (tok_rare(piece)->src_site)
        return tok_rare(piece)->src_site;
    Token *site = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, site, piece);
    site->loc    = at;
    site->len    = 1;
    site->col_no = 0;
    // The comptime copy of the body points back at itself, which would report
    // at the quote's first line.
    site->origin = NULL;
    for (char *p = piece->loc; p < at; p++)
        if (*p == '\n')
            site->line_no++;
    return site;
}

// Past the backtick text opening at `p`, or `p` if it is not closed.
static int skip_backtick(const char *s, int p, int end) {
    int delim = strncmp(s + p, "```", 3) == 0 ? 3 : 1;
    for (int i = p + delim; i < end; i++) {
        if (s[i] == '\\')
            i++;
        else if (strncmp(s + i, "```", delim) == 0)
            return i + delim;
    }
    return p;
}

static bool is_ident_byte(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

// Past the number, string, character literal, comment or backtick text at `p`;
// `p` itself when none of those starts there.
static int skip_opaque(const char *s, int p, int end) {
    // A whole number, so a digit separator does not open a character literal.
    if (isdigit((unsigned char)s[p]) && (!p || !is_ident_byte(s[p - 1]))) {
        while (p < end && (is_ident_byte(s[p]) || s[p] == '.' || s[p] == '\''))
            p++;
        return p;
    }
    if (s[p] == '"' || s[p] == '\'') {
        for (int i = p + 1; i < end && s[i] != '\n'; i++) {
            if (s[i] == '\\')
                i++;
            else if (s[i] == s[p])
                return i + 1;
        }
        return p;
    }
    if (strncmp(s + p, "//", 2) == 0) {
        while (p < end && s[p] != '\n')
            p++;
        return p;
    }
    if (strncmp(s + p, "/*", 2) == 0) {
        char *close = strstr(s + p + 2, "*/");
        return close && close < s + end ? (int)(close - s) + 2 : p;
    }
    return s[p] == '`' ? skip_backtick(s, p, end) : p;
}

// `items` with room for one more than `n`.
static void *grown(VirtualMachine *vm, void *items, int n, int *cap,
                   size_t size) {
    if (n < *cap)
        return items;
    *cap      = *cap ? *cap * 2 : 4;
    void *more = arena_alloc(&vm->compiler.parser_arena, *cap * size);
    if (n)
        memcpy(more, items, n * size);
    return more;
}

// Reads the `${` at `p`; returns the end of the hole.
static int read_hole(VirtualMachine *vm, Quote *q, int p, int end) {
    Token *site  = quote_site(vm, q->from[p], q->src[p]);
    int    depth = 1, i = p + 2;
    bool   blank = true;
    while (i < end) {
        int next = skip_opaque(q->text, i, end);
        if (next != i) {
            blank = blank && q->text[i] == '/';
            i     = next;
            continue;
        }
        if (q->text[i] == '{')
            depth++;
        else if (q->text[i] == '}' && --depth == 0)
            break;
        blank = blank && isspace((unsigned char)q->text[i]);
        i++;
    }
    if (i >= end)
        error_tok(vm, site, "unclosed '${' in token quote");
    if (blank)
        error_tok(vm, site, "empty splice");
    q->holes = grown(vm, q->holes, q->num_holes, &q->cap_holes, sizeof(Hole));
    q->holes[q->num_holes++] = (Hole){p, i + 1};
    return i + 1;
}

static int skip_space(const char *s, int p, int end) {
    while (p < end && isspace((unsigned char)s[p]))
        p++;
    return p;
}

// Reads what follows a group's `)`: an operator, or one token and then one.
static void read_group_end(VirtualMachine *vm, Quote *q, Group *g, int p,
                           int end) {
    const char *s    = q->text;
    Token      *site = quote_site(vm, q->from[g->start], q->src[g->start]);
    p                = skip_space(s, p, end);
    int from         = p;
    while (p < end && is_ident_byte(s[p]))
        p++;
    if (p == from)
        while (p < end && ispunct((unsigned char)s[p]) &&
               !strchr("*+?()[]{}\"'`$", s[p]))
            p++;
    g->sep = arena_strndup(vm, s + from, p - from);
    p      = skip_space(s, p, end);
    if (p >= end || !strchr("*+?", s[p]))
        error_tok(vm, site,
                  "'$(...)' needs '*', '+' or '?' after it, or a separator "
                  "and then '*' or '+'");
    g->op  = s[p];
    g->end = p + 1;
    if (!*g->sep)
        return;
    if (g->op == '?')
        error_tok(vm, site, "'$(...)?' takes no separator");
    Token *sep = tokenize_string(vm, "<separator>", (char *)g->sep);
    if (sep->next->kind != TK_EOF)
        error_tok(vm, site, "the separator '%s' is more than one token",
                  g->sep);
}

static void find_holes(VirtualMachine *vm, Quote *q, int begin, int end) {
    int open = -1; // the group `p` is in
    for (int p = begin; p < end;) {
        const char *s    = q->text + p;
        int         next = skip_opaque(q->text, p, end);
        if (next != p) {
            p = next;
        } else if (strncmp(s, "${", 2) == 0) {
            p = read_hole(vm, q, p, end);
        } else if (strncmp(s, "$(", 2) == 0) {
            int n     = q->num_groups;
            q->groups = grown(vm, q->groups, n, &q->cap_groups, sizeof(Group));
            q->groups[n] = (Group){.start = p, .parent = open};
            open         = q->num_groups++;
            p           += 2;
        } else if (open >= 0 && *s == ')' &&
                   !q->groups[open].parens) {
            Group *g = &q->groups[open];
            read_group_end(vm, q, g, p + 1, end);
            g->close = p;
            p    = g->end;
            open = g->parent;
        } else {
            if (open >= 0)
                q->groups[open].parens += (*s == '(') - (*s == ')');
            p++;
        }
    }
    if (open >= 0) {
        int at = q->groups[open].start;
        error_tok(vm, quote_site(vm, q->from[at], q->src[at]),
                  "unclosed '$(' in token quote");
    }
}

// Reads one piece's body from its source, as read_raw_text delimits it. The
// entry past the text is left at the piece's closing delimiter.
static void add_piece(VirtualMachine *vm, Quote *q, Token *piece,
                      bool reader) {
    Token *span = tok_lit(piece)->body;
    if (span) { // from `#pragma cccc reader`: no delimiters, no escapes
        for (int i = 0; i <= span->len; i++) {
            q->text[i] = i < span->len ? span->loc[i] : '\0';
            q->src[i]  = span->loc + i;
            q->from[i] = span;
        }
        q->len = span->len;
        return;
    }

    char *quote = piece->loc + (reader ? tok_lit(piece)->name_len : 0);
    int   delim = strncmp(quote, "```", 3) == 0 ? 3 : 1;
    char *body  = quote + delim;
    char *end   = piece->loc + piece->len - delim;
    if (delim == 3 && *body == '\n')
        body++;

    if (q->len) {
        q->text[q->len] = '\n';
        q->src[q->len]  = body;
        q->from[q->len] = piece;
        q->len++;
    }
    int begin = q->len;
    for (char *p = body; p < end; p++) {
        int bytes = 1;
        if (*p == '\\') {
            if (p[1] == '`')
                p++;
            else
                bytes = 2;
        }
        for (int i = 0; i < bytes; i++) {
            if (i)
                p++;
            q->text[q->len] = *p;
            q->src[q->len]  = p;
            q->from[q->len] = piece;
            q->len++;
        }
    }
    q->text[q->len] = '\0';
    q->src[q->len]  = end;
    q->from[q->len] = piece;
    if (!reader)
        find_holes(vm, q, begin, q->len);
}

// The pieces of the run `raw` starts, as one text.
static Quote read_pieces(VirtualMachine *vm, Token *raw, bool reader) {
    size_t size = 1;
    for (Token *t = raw; t; t = t == raw ? tok_lit(raw)->pieces : t->next)
        size += (tok_lit(t)->body ? tok_lit(t)->body->len : t->len) + 1;

    Quote q   = {0};
    q.text    = arena_alloc(&vm->compiler.parser_arena, size);
    q.src     = arena_alloc(&vm->compiler.parser_arena, size * sizeof *q.src);
    q.from    = arena_alloc(&vm->compiler.parser_arena, size * sizeof *q.from);
    q.text[0] = '\0';
    // Only the first piece carries the reader name.
    for (Token *t = raw; t; t = t == raw ? tok_lit(raw)->pieces : t->next)
        add_piece(vm, &q, t, reader);
    return q;
}

// Tokenizes `len` bytes as part of the file `like` is in.
static Token *tokenize_part(VirtualMachine *vm, Token *like, const char *text,
                            int len, int line) {
    // Newlines in front give lexical errors the right line number.
    char *buf = arena_alloc(&vm->compiler.parser_arena, line + len + 2);
    memset(buf, '\n', line);
    memcpy(buf + line, text, len);
    buf[line + len]     = '\n';
    buf[line + len + 1] = '\0';
    File *file          = new_file(vm, like->file->name,
                                   -(vm->compiler.embedded_file_no + 1), buf);
    vm->compiler.embedded_file_no++;
    return reject_deferred_errors(vm, tokenize(vm, file));
}

// Appends the tokens of `text` after `cur`, reporting at `site`.
static Token *append_text(VirtualMachine *vm, Token *cur, Token *site,
                          const char *text, int len) {
    Token *tok = tokenize_part(vm, site, text, len, 0);
    for (; tok->kind != TK_EOF; tok = tok->next) {
        tok->line_no                    = site->line_no;
        tok->line_final                 = site->line_final;
        tok->col_no                     = 0;
        tok->at_bol                     = false;
        tok->filename                   = site->filename;
        tok->state                      = site->state;
        tok_rare_mut(vm, tok)->src_site = site;
        cur = cur->next = tok;
    }
    return cur;
}

static char *escape_c_string(VirtualMachine *vm, const char *s) {
    char *out = arena_alloc(&vm->compiler.parser_arena, strlen(s) * 4 + 3);
    char *p   = out;
    *p++      = '"';
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c == 0x7f) {
            p += snprintf(p, 5, "\\%03o", c);
            continue;
        }
        if (c == '"' || c == '\\')
            *p++ = '\\';
        *p++ = (char)c;
    }
    *p++ = '"';
    *p   = '\0';
    return out;
}

static void blank_out(char *s, int from, int to) {
    for (int p = from; p < to; p++)
        if (s[p] != '\n')
            s[p] = ' ';
}

// The arguments a quote with groups takes after its values.
static char *group_arguments(VirtualMachine *vm, Quote *q) {
    char *text = "(const char*[]){";
    for (int i = 0; i < q->num_holes; i++) {
        Hole *h = &q->holes[i];
        text    = arena_format(
            vm, "%s%s,", text,
            escape_c_string(vm, arena_strndup(vm, q->text + h->start,
                                                 h->end - h->start)));
    }
    text = arena_format(vm, "%s},%d,(int[]){", text, q->num_holes);
    for (int i = 0; i < q->num_groups; i++) {
        Group *g = &q->groups[i];
        text = arena_format(vm, "%s%d,%d,%d,", text, g->start, g->end, g->op);
    }
    text = arena_format(vm, "%s},(const char*[]){", text);
    for (int i = 0; i < q->num_groups; i++)
        text = arena_format(vm, "%s%s,", text,
                            escape_c_string(vm, q->groups[i].sep));
    return arena_format(vm, "%s},%d)", text, q->num_groups);
}

// The call that builds the quote starting at `raw`, followed by an EOF.
static Token *lower_quote(VirtualMachine *vm, Token *raw) {
    Quote q = read_pieces(vm, raw, false);

    char *tmpl = arena_strdup(vm, q.text);
    for (int i = 0; i < q.num_holes; i++)
        blank_out(tmpl, q.holes[i].start, q.holes[i].end);
    for (int i = 0; i < q.num_groups; i++) {
        Group *g    = &q.groups[i];
        bool   used = false;
        blank_out(tmpl, g->start, g->start + 2);
        blank_out(tmpl, g->close, g->end);
        for (int h = 0; h < q.num_holes; h++)
            used |= q.holes[h].start > g->start && q.holes[h].end <= g->close;
        if (!used)
            error_tok(vm, quote_site(vm, q.from[g->start], q.src[g->start]),
                      "'$(...)%c' needs a '${...}' in it", g->op);
    }

    Token *site = quote_site(vm, raw, raw->loc);

    // Lexical errors in the template are compile errors, not run-time ones.
    Token *check = tokenize_part(vm, raw, tmpl, (int)strlen(tmpl),
                                 raw->line_no > 0 ? raw->line_no - 1 : 0);
    for (; check->kind != TK_EOF; check = check->next)
        if (check->at_bol && equal(check, "#"))
            error_tok(vm, site, "token quote: directives are not allowed");

    Token  head = {0};
    Token *cur  = &head;
    char  *text =
        arena_format(vm, "%s(%s,",
                     q.num_groups ? "__builtin_tok_quote_groups"
                                  : "__builtin_tok_quote",
                     escape_c_string(vm, tmpl));
    cur = append_text(vm, cur, site, text, (int)strlen(text));
    if (!q.num_holes) {
        cur = append_text(vm, cur, site, "0,0,0)", 6);
    } else {
        cur = append_text(vm, cur, site, "(int[]){", 8);
        for (int i = 0; i < q.num_holes; i++) {
            text = arena_format(vm, "%d,", q.holes[i].start);
            cur  = append_text(vm, cur, site, text, (int)strlen(text));
        }
        const char *open = q.num_groups ? "},(void*[]){("
                                        : "},(struct __cccc_Token*[]){(";
        cur              = append_text(vm, cur, site, open, (int)strlen(open));
        for (int i = 0; i < q.num_holes; i++) {
            if (i)
                cur = append_text(vm, cur, site, "),(", 3);
            int    from = q.holes[i].start + 2;
            Token *at   = quote_site(vm, q.from[from], q.src[from]);
            cur         = append_text(vm, cur, at, q.text + from,
                                      q.holes[i].end - 1 - from);
        }
        text = q.num_groups
                   ? arena_format(vm, ")},%s", group_arguments(vm, &q))
                   : arena_format(vm, ")},%d)", q.num_holes);
        cur  = append_text(vm, cur, site, text, (int)strlen(text));
    }

    Token *eof = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, eof, cur);
    eof->kind = TK_EOF;
    eof->len  = 0;
    eof->next = NULL;
    cur->next = eof;
    return head.next;
}

// Splices are macro-expanded here, with the macros left after the comptime
// preprocess. A quote written inside a splice is lowered when the walk reaches
// it in the expansion.
Token *cc_lower_token_quotes(VirtualMachine *vm, Token *tok) {
    Token  head = {0};
    Token *prev = &head;
    head.next   = tok;
    while (prev->next && prev->next->kind != TK_EOF) {
        Token *raw = prev->next;
        if (raw->kind != TK_RAW || tok_lit(raw)->name_len) {
            prev = raw;
            continue;
        }
        Token *call = cc_expand_macros_only(vm, lower_quote(vm, raw));
        Token *last = call;
        while (last->next->kind != TK_EOF)
            last = last->next;
        last->next = raw->next;
        prev->next = call;
    }
    return head.next;
}

// What a hole stands for: a token list, or a list of them.
typedef struct {
    void *p;
    bool  is_seq;
} HoleValue;

enum { GROUP_START, GROUP_END, GROUP_OP, GROUP_INTS };

// A template being filled in.
typedef struct {
    VirtualMachine    *vm;
    char              *text;
    Token            **tokens;
    int                num_tokens;
    const int         *offsets; // of the holes
    const char *const *names;
    int                num_holes;
    const int         *groups; // GROUP_INTS each
    const char *const *seps;
    int                num_groups;
    Token             *cur; // last token of the output
} Filler;

static int first_token(Filler *f, int offset) {
    int lo = 0, hi = f->num_tokens;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (f->tokens[mid]->loc - f->text < offset)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static int first_hole(Filler *f, int offset) {
    int i = 0;
    while (i < f->num_holes && f->offsets[i] < offset)
        i++;
    return i;
}

static bool is_empty(HoleValue v) {
    return !v.p || (v.is_seq && !((TokenSeq *)v.p)->len);
}

static void fill(Filler *f, int from, int to, int group, HoleValue *values);

// The list that sets how often a group repeats.
static TokenSeq *repeated_list(Filler *f, int from, int to, char op,
                               HoleValue *values) {
    int found = -1, first = first_hole(f, from);
    for (int i = first; i < f->num_holes && f->offsets[i] < to; i++) {
        if (!values[i].is_seq)
            continue;
        TokenSeq *s = values[i].p, *other = found < 0 ? s : values[found].p;
        if (s->len != other->len)
            fail(f->vm, NULL,
                 arena_format(f->vm,
                              "'%s' has %d entries and '%s' has %d in one "
                              "'$(...)%c'",
                              f->names[found], other->len, f->names[i], s->len,
                              op));
        if (found < 0)
            found = i;
    }
    if (found < 0)
        fail(f->vm, NULL,
             arena_format(f->vm,
                          "'%s' is not a TokenSeq *, so '$(...)%c' has nothing "
                          "to repeat over",
                          f->names[first], op));
    TokenSeq *s = values[found].p;
    if (op == '+' && !s->len)
        fail(f->vm, NULL,
             arena_format(f->vm, "'%s' has no entries for a '$(...)+'",
                          f->names[found]));
    return s;
}

static void fill_group(Filler *f, int group, HoleValue *values) {
    const int *g    = f->groups + group * GROUP_INTS;
    int        from = g[GROUP_START], to = g[GROUP_END];
    if (g[GROUP_OP] == '?') {
        for (int i = first_hole(f, from);
             i < f->num_holes && f->offsets[i] < to; i++)
            if (is_empty(values[i]))
                return;
        fill(f, from, to, group, values);
        return;
    }

    TokenSeq  *list  = repeated_list(f, from, to, (char)g[GROUP_OP], values);
    HoleValue *round = arena_alloc(&f->vm->compiler.parser_arena,
                                   f->num_holes * sizeof(*round));
    Token     *sep   = *f->seps[group]
                           ? tokenize_string(f->vm, "<cccc token quote>",
                                             (char *)f->seps[group])
                           : NULL;
    memcpy(round, values, f->num_holes * sizeof(*round));
    for (int n = 0; n < list->len; n++) {
        for (int i = first_hole(f, from);
             i < f->num_holes && f->offsets[i] < to; i++)
            if (values[i].is_seq) {
                TokenSeq *s = values[i].p;
                round[i]    = (HoleValue){s->items[n], s->nested};
            }
        if (n && sep) {
            f->cur         = copy_token_onto(f->vm, f->cur, sep);
            f->cur->at_bol = false;
        }
        Token *last = f->cur;
        fill(f, from, to, group, round);
        if (n && f->cur != last)
            last->next->has_space = true;
    }
}

static void fill_hole(Filler *f, int hole, HoleValue v) {
    if (v.is_seq)
        fail(f->vm, NULL,
             arena_format(f->vm, "'%s' is a list, and needs a '$(...)*' around "
                                 "it for each level",
                          f->names[hole]));
    Token *last = f->cur;
    for (Token *t = v.p; t && t->kind != TK_EOF; t = t->next)
        f->cur = copy_token_onto(f->vm, f->cur, t);
    if (f->cur == last)
        return;
    int at                = f->offsets[hole];
    last->next->at_bol    = false;
    last->next->has_space = at > 0 && isspace((unsigned char)f->text[at - 1]);
}

// Copies the template between two offsets, directly inside `group`.
static void fill(Filler *f, int from, int to, int group, HoleValue *values) {
    int t = first_token(f, from), h = first_hole(f, from), g = group + 1;
    for (;;) {
        int at_token = t < f->num_tokens
                           ? (int)(f->tokens[t]->loc - f->text)
                           : INT_MAX;
        int at_hole  = h < f->num_holes ? f->offsets[h] : INT_MAX;
        int at_group = g < f->num_groups
                           ? f->groups[g * GROUP_INTS + GROUP_START]
                           : INT_MAX;
        int at       = at_token < at_hole ? at_token : at_hole;
        if ((at_group < at ? at_group : at) >= to)
            return;
        if (at_group < at) {
            int end = f->groups[g * GROUP_INTS + GROUP_END];
            fill_group(f, g, values);
            t = first_token(f, end);
            h = first_hole(f, end);
            while (g < f->num_groups &&
                   f->groups[g * GROUP_INTS + GROUP_START] < end)
                g++;
        } else if (at_hole < at_token) {
            fill_hole(f, h, values[h]);
            h++;
        } else {
            f->cur = copy_token_onto(f->vm, f->cur, f->tokens[t++]);
        }
    }
}

// Comptime code can call the builtins itself, with offsets of its own.
static void check_offsets(Filler *f, int len) {
    bool ok = f->num_holes >= 0 && f->num_groups >= 0 &&
              (!f->num_holes || f->offsets) &&
              (!f->num_groups || (f->names && f->groups && f->seps));
    int last = 0;
    for (int i = 0; ok && i < f->num_holes; last = f->offsets[i++])
        ok = f->offsets[i] >= last && f->offsets[i] <= len;
    last = 0;
    for (int i = 0; ok && i < f->num_groups; i++) {
        const int *g    = f->groups + i * GROUP_INTS;
        int        hole = first_hole(f, g[GROUP_START]);
        ok = g[GROUP_START] >= last && g[GROUP_END] > g[GROUP_START] &&
             g[GROUP_END] <= len && hole < f->num_holes &&
             f->offsets[hole] < g[GROUP_END] && f->seps[i];
        last = g[GROUP_START];
    }
    if (!ok)
        fail(f->vm, NULL, "token quote: bad splice offsets");
}

static Token *fill_template(Filler *f, const char *tmpl, HoleValue *values) {
    VirtualMachine *vm = f->vm;
    check_offsets(f, (int)strlen(tmpl));
    f->text            = arena_strdup(vm, tmpl);
    File *file         = new_file(vm, "<cccc token quote>",
                                  -(vm->compiler.embedded_file_no + 1), f->text);
    vm->compiler.embedded_file_no++;
    Token *tok = reject_deferred_errors(vm, tokenize(vm, file));
    int    n   = 0;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next)
        n++;
    f->tokens = arena_alloc(&vm->compiler.parser_arena,
                            (n + 1) * sizeof(*f->tokens));
    for (; tok->kind != TK_EOF; tok = tok->next)
        f->tokens[f->num_tokens++] = tok;
    Token head = {0};
    f->cur     = &head;
    fill(f, 0, INT_MAX, -1, values);
    return finish_list(vm, &head, f->cur);
}

CC_BUILTIN(__builtin_tok_quote, 4);
Token *__builtin_tok_quote(const char *tmpl, const int *offsets,
                           Token **splices, int count) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !tmpl)
        return NULL;
    HoleValue *values = arena_alloc(&vm->compiler.parser_arena,
                                    (count > 0 ? count + 1 : 1) * sizeof(*values));
    for (int i = 0; i < count; i++)
        values[i] = (HoleValue){splices[i], false};
    Filler f = {.vm = vm, .offsets = offsets, .num_holes = count};
    return fill_template(&f, tmpl, values);
}

CC_BUILTIN(__builtin_tok_quote_groups, 8);
Token *__builtin_tok_quote_groups(const char *tmpl, const int *offsets,
                                  void **splices, const char **names,
                                  int count, const int *groups,
                                  const char **seps, int num_groups) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !tmpl)
        return NULL;
    HoleValue *values = arena_alloc(&vm->compiler.parser_arena,
                                    (count > 0 ? count + 1 : 1) * sizeof(*values));
    for (int i = 0; i < count; i++) {
        bool is_seq = splices[i] &&
                      cccc_comptime_handle_ok(vm, splices[i], CC_H_TOKEN_SEQ);
        if (!is_seq && !cccc_comptime_handle_ok(vm, splices[i], CC_H_TOKEN))
            fail(vm, NULL,
                 arena_format(vm, "'%s' is not a Token * or a TokenSeq *",
                              names[i]));
        values[i] = (HoleValue){splices[i], is_seq};
    }
    Filler f = {.vm         = vm,
                .offsets    = offsets,
                .names      = names,
                .num_holes  = count,
                .groups     = groups,
                .seps       = seps,
                .num_groups = num_groups};
    return fill_template(&f, tmpl, values);
}

// --- Syntax macros -----------------------------------------------------------

#define SYNTAX_DEPTH_LIMIT 128

CC_BUILTIN(__builtin_reader_error, 3);
void __builtin_reader_error(struct Reader *r, int offset,
                            const char *message) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    if (!r)
        fail(vm, NULL, "ReaderError: Reader is NULL");
    Token *at = r->call;
    if (offset >= 0) {
        int i = offset < r->map.len ? offset : r->map.len;
        at    = quote_site(vm, r->map.from[i], r->map.src[i]);
        tok_rare_mut(vm, at)->expansion = tok_rare(r->call)->expansion;
    }
    fail(vm, at, message ? message : "ReaderError");
}

CC_BUILTIN(__builtin_tok_toplevel, 1);
void __builtin_tok_toplevel(Token *tokens) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    struct SyntaxAttempt *a = cc_tooling(vm)->syntax_try;
    if (!a)
        fail(vm, NULL,
             "TokToplevel: only a syntax macro or reader can use it");
    for (Token *t = tokens; t && t->kind != TK_EOF; t = t->next)
        a->hoisted_tail = copy_token_onto(vm, a->hoisted_tail, t);
}

static SyntaxReg *last_reg(SyntaxReg *r) {
    while (r && r->next)
        r = r->next;
    return r;
}

CcSyntaxMark cc_syntax_mark(VirtualMachine *vm) {
    return (CcSyntaxMark){.syntax = last_reg(vm->compiler.syntax_regs),
                          .pragma = last_reg(vm->compiler.pragma_regs),
                          .misses = vm->compiler.pragma_misses};
}

SyntaxReg *cc_syntax_since(VirtualMachine *vm, const CcSyntaxMark *m) {
    return m->syntax ? m->syntax->next : vm->compiler.syntax_regs;
}

void cc_syntax_rollback(VirtualMachine *vm, const CcSyntaxMark *m) {
    if (m->syntax)
        m->syntax->next = NULL;
    else
        vm->compiler.syntax_regs = NULL;
    if (m->pragma)
        m->pragma->next = NULL;
    else
        vm->compiler.pragma_regs = NULL;
    vm->compiler.pragma_misses = m->misses;
}

// Whether `r` was made by `input` in `path` (NULL: anywhere in it).
static bool made_by(SyntaxReg *r, int input, const char *path) {
    if (r->input != input)
        return false;
    char buf[PATH_MAX];
    return !path || (realpath(r->def_tok->file->name, buf) && !strcmp(buf, path));
}

// Moves the registrations `made_by` matches from `*list` to `*out`, in order.
static void take_regs(SyntaxReg **list, SyntaxReg **out, int input,
                      const char *path) {
    SyntaxReg **tail = out;
    while (*list) {
        SyntaxReg *r = *list;
        if (made_by(r, input, path)) {
            *list   = r->next;
            r->next = NULL;
            *tail   = r;
            tail    = &r->next;
        } else {
            list = &r->next;
        }
    }
}

static void append_regs(SyntaxReg **list, SyntaxReg *regs) {
    while (*list)
        list = &(*list)->next;
    *list = regs;
}

void cc_syntax_replace_begin(VirtualMachine *vm, int input, const char *path,
                             CcSyntaxReplaced *old) {
    *old = (CcSyntaxReplaced){.input  = input,
                              .whole  = !path,
                              .misses = vm->compiler.pragma_misses};
    take_regs(&vm->compiler.syntax_regs, &old->syntax, input, path);
    take_regs(&vm->compiler.pragma_regs, &old->pragma, input, path);
    // A copy without the file's, so the list itself can be put back.
    PragmaMiss **tail = &vm->compiler.pragma_misses;
    *tail             = NULL;
    for (PragmaMiss *m = old->misses; m; m = m->next) {
        if (!path && m->input == input)
            continue;
        PragmaMiss *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(*copy));
        *copy            = (PragmaMiss){m->tok, m->input, NULL};
        *tail            = copy;
        tail             = &copy->next;
    }
    if (!path && input < vm->compiler.input_macro_count) {
        old->table = vm->compiler.input_macros[input];
        memset(&vm->compiler.input_macros[input], 0, sizeof(HashMap));
    }
}

void cc_syntax_replace_commit(CcSyntaxReplaced *old) {
    hashmap_deinit(&old->table);
}

void cc_syntax_replace_rollback(VirtualMachine *vm, CcSyntaxReplaced *old,
                                const CcSyntaxMark *since) {
    cc_syntax_rollback(vm, since);
    append_regs(&vm->compiler.syntax_regs, old->syntax);
    append_regs(&vm->compiler.pragma_regs, old->pragma);
    vm->compiler.pragma_misses = old->misses;
    int input = old->input;
    if (old->whole && input < vm->compiler.input_macro_count) {
        hashmap_deinit(&vm->compiler.input_macros[input]);
        vm->compiler.input_macros[input] = old->table;
    }
}

HashMap *cc_fn_input_macros(VirtualMachine *vm, Obj *fn) {
    if (!fn)
        return NULL;
    int  input = cc_obj_input(vm, fn);
    char path[PATH_MAX];
    if (input < 0 && fn->tok && fn->tok->file &&
        realpath(fn->tok->file->name, path)) {
        bool root;
        input = cc_reload_input(vm, path, &root);
    }
    if (input < 0 || input >= vm->compiler.input_macro_count ||
        !vm->compiler.input_macros[input].buckets)
        return NULL;
    return &vm->compiler.input_macros[input];
}

void cc_syntax_end_input(VirtualMachine *vm, int input, Token *first) {
    for (SyntaxReg *r = vm->compiler.syntax_regs; r; r = r->next)
        if (r->input == input)
            r->first = first;
    if (input >= vm->compiler.input_macro_count) {
        int      count  = input + 1;
        HashMap *tables = realloc(vm->compiler.input_macros,
                                  count * sizeof(HashMap));
        if (!tables)
            error("out of memory");
        memset(tables + vm->compiler.input_macro_count, 0,
               (count - vm->compiler.input_macro_count) * sizeof(HashMap));
        vm->compiler.input_macros      = tables;
        vm->compiler.input_macro_count = count;
    }
    vm->compiler.input_macros[input] = hashmap_snapshot(&vm->compiler.macros);
}

typedef struct {
    VirtualMachine *vm;
    int             input;
    SyntaxReg     **active; // in the order the walk reached them
    int             count;
    bool            changed;
    RegionOp       *saved; // values pushed by pragmas, the latest first
} Expander;

static void resume_regions(Expander *x, Token *tok);

static void activate(Expander *x, SyntaxReg *reg) {
    reg->seen = true;
    for (int i = 0; i < x->count; i++) {
        SyntaxReg *a = x->active[i];
        if (strcmp(a->name, reg->name))
            continue;
        // A header without a guard, included twice.
        if (!strcmp(a->fn_name, reg->fn_name) && a->reader == reg->reader)
            return;
        if (a->reader != reg->reader)
            error_tok(x->vm, reg->def_tok,
                      "'%s' is registered as both a syntax macro and a reader",
                      reg->name);
        if (reg->reader)
            error_tok(x->vm, reg->def_tok,
                      "reader '%s' is defined twice, first at %s:%d",
                      reg->name, cc_tok_file(a->def_tok),
                      cc_tok_line(a->def_tok));
        if (strcmp(a->def_tok->file->name, reg->def_tok->file->name))
            error_tok(x->vm, reg->def_tok,
                      "syntax macro '%s' has cases in two files: %s and %s",
                      reg->name, a->def_tok->file->name,
                      reg->def_tok->file->name);
    }
    x->active[x->count++] = reg;
}

// The walk has passed `tok`.
static void activate_after(Expander *x, Token *tok) {
    for (SyntaxReg *r = x->vm->compiler.syntax_regs; r; r = r->next)
        if (!r->seen && cc_syntax_reg_applies(r, x->input) && r->after == tok)
            activate(x, r);
}

// The walk has reached `tok`: registrations at the start of its input.
static void activate_at_start(Expander *x, Token *tok) {
    for (SyntaxReg *r = x->vm->compiler.syntax_regs; r; r = r->next)
        if (!r->seen && cc_syntax_reg_applies(r, x->input) && !r->after &&
            r->first == tok)
            activate(x, r);
}

// The registration that makes `tok` a use: a trigger name, or a reader call.
static SyntaxReg *find_active(Expander *x, Token *tok) {
    bool   reader = tok->kind == TK_RAW;
    size_t len    = reader ? (size_t)tok_lit(tok)->name_len : (size_t)tok->len;
    if (!len || (!reader && tok->kind != TK_IDENT))
        return NULL;
    for (int i = 0; i < x->count; i++) {
        SyntaxReg *r = x->active[i];
        if (r->reader == reader && strlen(r->name) == len &&
            !memcmp(r->name, tok->loc, len))
            return r;
    }
    return NULL;
}

static Token *copy_token_alone(VirtualMachine *vm, Token *tok) {
    Token head = {0};
    copy_token_onto(vm, &head, tok);
    head.next->next = NULL;
    return head.next;
}

static ExpansionFrame *syntax_frame(VirtualMachine *vm, ExpansionKind kind,
                                    SyntaxReg *reg, Token *site,
                                    ExpansionFrame *parent) {
    ExpansionFrame *frame =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ExpansionFrame));
    *frame = (ExpansionFrame){.kind       = kind,
                              .name       = reg->name,
                              .call_tok   = site,
                              .target_tok = reg->def_tok,
                              .parent     = parent};
    return frame;
}

static noreturn void pattern_error(VirtualMachine *vm, SyntaxReg *reg,
                                   const char *message) {
    error_tok(vm, reg->def_tok, "syntax macro '%s': %s", reg->name, message);
}

static bool touches(Token *a, Token *b) {
    return a->loc + a->len == b->loc;
}

typedef struct {
    VirtualMachine       *vm;
    SyntaxReg            *reg;
    struct SyntaxPattern *p;
} PatCompiler;

static void *pat_alloc(PatCompiler *pc, size_t size) {
    return memset(arena_alloc(&pc->vm->compiler.parser_arena, size + 1), 0,
                  size);
}

// The `$` of a `$(`.
static bool opens_repeat(Token *t) {
    return t->len == 1 && t->loc[0] == '$' && equal(t->next, "(") &&
           touches(t, t->next);
}

// Reads what follows the `)` at `t` into `g`; returns the operator.
static Token *read_operator(PatCompiler *pc, Token *t, PatStep *g) {
    static const char OPS[] = "*+?";
    Token            *op    = t->next;
    bool is_op = op->kind != TK_EOF && op->len == 1 && strchr(OPS, *op->loc);
    if (!is_op && op->kind != TK_EOF && !closer_of(op) && !is_closer(op) &&
        op->loc[0] != '$') {
        g->sep = arena_strndup(pc->vm, op->loc, op->len);
        op     = op->next;
        is_op  = op->kind != TK_EOF && op->len == 1 && strchr(OPS, *op->loc);
    }
    if (!is_op)
        pattern_error(pc->vm, pc->reg,
                      "'$(...)' needs '*', '+' or '?' after it, or a separator "
                      "and then '*' or '+'");
    g->op = *op->loc;
    if (g->sep && g->op == '?')
        pattern_error(pc->vm, pc->reg, "'$(...)?' takes no separator");
    return op;
}

// Reads steps from `t` up to the end of the pattern, or of the group they are
// in, and returns that token.
static Token *read_steps(PatCompiler *pc, Token *t, bool in_group,
                         PatStep **out, int *count);

static Token *read_group(PatCompiler *pc, Token *t, PatStep *g) {
    struct SyntaxPattern *p = pc->p;
    g->kind                 = PAT_GROUP;
    g->first = p->num_captures;
    t        = read_steps(pc, t->next->next, true, &g->body, &g->count);
    g->last  = p->num_captures;
    t        = read_operator(pc, t, g);
    if (g->op != '?')
        for (int i = g->first; i < g->last; i++)
            p->captures[i].depth++;
    bool solid = false;
    for (int i = 0; i < g->count; i++)
        solid |= g->body[i].kind != PAT_GROUP || g->body[i].op == '+';
    if (!solid)
        pattern_error(pc->vm, pc->reg,
                      "a '$(...)' needs something in it that is always there");
    return t;
}

static void read_capture(PatCompiler *pc, Token **at, PatStep *step) {
    static const struct {
        const char *name;
        PatKind     kind;
    } KINDS[] = {
        {"ident", PAT_IDENT},   {"int", PAT_INT},     {"float", PAT_FLOAT},
        {"string", PAT_STRING}, {"const", PAT_CONST}, {"list", PAT_LIST},
        {"array", PAT_ARRAY},   {"block", PAT_BLOCK}, {"expr", PAT_EXPR},
    };
    VirtualMachine *vm = pc->vm;
    Token          *t  = *at;
    step->kind         = PAT_TREE;
    step->text         = arena_strndup(vm, t->loc + 1, t->len - 1);
    Token *n           = t->next;
    if (equal(n, "...") && touches(t, n)) {
        step->kind = PAT_REST;
        t          = n;
    } else if (equal(n, ":") && touches(t, n) && n->next->kind != TK_EOF &&
               touches(n, n->next)) {
        t = n->next;
        for (size_t i = 0; i < sizeof KINDS / sizeof KINDS[0]; i++)
            if (spelled(t, KINDS[i].name))
                step->kind = KINDS[i].kind;
        if (step->kind == PAT_TREE)
            pattern_error(vm, pc->reg,
                          arena_format(vm, "unknown capture kind '%.*s'",
                                       t->len, t->loc));
    }
    *at                     = t;
    struct SyntaxPattern *p = pc->p;
    for (int i = 0; i < p->num_captures; i++)
        if (!strcmp(p->captures[i].name, step->text))
            pattern_error(vm, pc->reg,
                          arena_format(vm, "'$%s' is captured twice",
                                       step->text));
    step->capture                    = p->num_captures++;
    p->captures[step->capture].name  = step->text;
    p->captures[step->capture].depth = 0;
}

static Token *read_steps(PatCompiler *pc, Token *t, bool in_group,
                         PatStep **out, int *count) {
    int size = 0;
    for (Token *u = t; u->kind != TK_EOF; u = u->next)
        size++;
    PatStep     *steps = pat_alloc(pc, size * sizeof(*steps));
    const char **open  = pat_alloc(pc, size * sizeof(*open));
    int          nest = 0, n = 0;
    for (; t->kind != TK_EOF; t = t->next) {
        PatStep *step = &steps[n];
        if (t->len > 1 && t->loc[0] == '$') {
            read_capture(pc, &t, step);
        } else if (opens_repeat(t)) {
            t = read_group(pc, t, step);
        } else {
            step->text = arena_strndup(pc->vm, t->loc, t->len);
            if (closer_of(t)) {
                open[nest++] = closer_of(t);
            } else if (is_closer(t)) {
                if (!nest && in_group && equal(t, ")"))
                    break;
                if (!nest || !equal(t, open[--nest]))
                    pattern_error(pc->vm, pc->reg,
                                  "unbalanced brackets in the pattern");
            }
        }
        n++;
    }
    if (nest || (in_group && t->kind == TK_EOF))
        pattern_error(pc->vm, pc->reg, "unbalanced brackets in the pattern");
    *out   = steps;
    *count = n;
    return t;
}

// The steps after a place in the pattern: `steps[next..count]`, then what comes
// after the group they are in.
typedef struct Follow {
    PatStep             *steps;
    int                  next, count;
    PatStep             *group;
    const struct Follow *outer;
} Follow;

// The literals that can come at a place.
typedef struct {
    const char **texts;
    int          count;
    bool         open; // so can a capture, or the end of the pattern
} Stops;

static bool spelled_in(const char *const *texts, int n, const char *text) {
    for (int i = 0; i < n; i++)
        if (!strcmp(texts[i], text))
            return true;
    return false;
}

static void add_stop(PatCompiler *pc, Stops *s, const char *text) {
    if (spelled_in(s->texts, s->count, text))
        return;
    const char **more = pat_alloc(pc, (s->count + 1) * sizeof(*more));
    if (s->count)
        memcpy(more, s->texts, s->count * sizeof(*more));
    more[s->count++] = text;
    s->texts         = more;
}

// Adds what steps[i..count] can start with; true if they can match nothing.
static bool add_first(PatCompiler *pc, Stops *s, PatStep *steps, int i,
                      int count) {
    for (; i < count; i++) {
        PatStep *step = &steps[i];
        if (step->kind == PAT_LITERAL)
            add_stop(pc, s, step->text);
        else if (step->kind == PAT_GROUP)
            add_first(pc, s, step->body, 0, step->count);
        else
            s->open = true;
        if (step->kind != PAT_GROUP || step->op == '+')
            return false;
    }
    return true;
}

static void add_follow(PatCompiler *pc, Stops *s, const Follow *f) {
    if (!add_first(pc, s, f->steps, f->next, f->count))
        return;
    if (!f->outer) {
        s->open = true;
        return;
    }
    if (f->group->sep)
        add_stop(pc, s, f->group->sep);
    else if (f->group->op != '?')
        add_first(pc, s, f->group->body, 0, f->group->count);
    add_follow(pc, s, f->outer);
}

// Finds where each open-ended step stops.
static void find_stops(PatCompiler *pc, PatStep *steps, int count,
                       PatStep *group, const Follow *outer) {
    for (int i = 0; i < count; i++) {
        PatStep *step  = &steps[i];
        Follow   after = {steps, i + 1, count, group, outer};
        Stops    stops = {0};
        if (step->kind == PAT_GROUP) {
            Stops own = {0};
            add_follow(pc, &stops, &after);
            add_first(pc, &own, step->body, 0, step->count);
            int n = 0;
            for (int k = 0; k < stops.count; k++)
                if (!spelled_in(own.texts, own.count, stops.texts[k]))
                    stops.texts[n++] = stops.texts[k];
            stops.count = n;
            find_stops(pc, step->body, step->count, step, &after);
        } else if (step->kind == PAT_REST || step->kind == PAT_EXPR) {
            add_follow(pc, &stops, &after);
            if (stops.open)
                pattern_error(
                    pc->vm, pc->reg,
                    arena_format(pc->vm, "'$%s%s' needs a literal after it",
                                 step->text,
                                 step->kind == PAT_REST ? "..." : ":expr"));
        }
        step->stops     = stops.texts;
        step->num_stops = stops.count;
    }
}

static struct SyntaxPattern *compile_pattern(VirtualMachine *vm,
                                             SyntaxReg      *reg) {
    Token *tok   = reject_deferred_errors(
        vm, tokenize_string(vm, "<syntax pattern>", reg->pattern));
    int    count = 0;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next)
        count++;

    PatCompiler           pc = {vm, reg};
    struct SyntaxPattern *p = pc.p = pat_alloc(&pc, sizeof(*p));
    p->captures                    = pat_alloc(&pc, count * sizeof(*p->captures));
    read_steps(&pc, tok, false, &p->steps, &p->count);
    find_stops(&pc, p->steps, p->count, NULL, NULL);
    return p;
}

int cc_syntax_capture_index(struct SyntaxPattern *p, Token *name) {
    for (int i = 0; i < p->num_captures; i++)
        if (equal(name, p->captures[i].name))
            return i;
    return -1;
}

const char *cc_syntax_capture_name(struct SyntaxPattern *p, int index) {
    return p->captures[index].name;
}

int cc_syntax_capture_count(struct SyntaxPattern *p) {
    return p->num_captures;
}

int cc_syntax_capture_depth(struct SyntaxPattern *p, int index) {
    return p->captures[index].depth;
}

static Token *expect_class(VirtualMachine *vm, TokCursor *c, PatKind kind) {
    int  cls = classify(c->pos);
    bool ok;
    const char *what;
    switch (kind) {
        case PAT_INT:
            ok = cls == TOKEN_NUM && cc_pp_number_is_int(vm, c->pos);
            what = "an integer literal";
            break;
        case PAT_FLOAT:
            ok = cls == TOKEN_NUM && !cc_pp_number_is_int(vm, c->pos);
            what = "a floating literal";
            break;
        case PAT_STRING:
            ok   = cls == TOKEN_STR;
            what = "a string literal";
            break;
        default:
            ok = cls == TOKEN_NUM || cls == TOKEN_CHAR || cls == TOKEN_STR;
            what = "a literal";
            break;
    }
    return ok ? take(vm, c, c->pos->next) : expected(vm, c, what);
}

// --- Repeated captures -------------------------------------------------------

static TokenSeq *new_seq(VirtualMachine *vm) {
    TokenSeq *s = arena_alloc(&vm->compiler.parser_arena, sizeof(*s));
    *s          = (TokenSeq){0};
    cccc_comptime_handle_add(vm, s, CC_H_TOKEN_SEQ);
    return s;
}

static void seq_add(VirtualMachine *vm, TokenSeq *s, void *item, bool nested) {
    if (s->len == s->cap) {
        s->cap       = s->cap ? s->cap * 2 : 8;
        void **items = arena_alloc(&vm->compiler.parser_arena,
                                   s->cap * sizeof(*items));
        if (s->len)
            memcpy(items, s->items, s->len * sizeof(*items));
        s->items = items;
    }
    s->nested          = nested;
    s->items[s->len++] = item;
}

static TokenSeq *check_seq(TokenSeq *s) {
    if (!s)
        fail(__builtin_current_vm, NULL, "TokenSeq is NULL");
    return s;
}

static void seq_append(TokenSeq *s, void *item, bool nested) {
    VirtualMachine *vm = __builtin_current_vm;
    if (check_seq(s)->len && s->nested != nested)
        fail(vm, NULL,
             nested ? "TokSeqAddSeq: the list holds Token * entries"
                    : "TokSeqAdd: the list holds TokenSeq * entries");
    seq_add(vm, s, item, nested);
}

static void *seq_entry(TokenSeq *s, int index, bool nested) {
    VirtualMachine *vm = __builtin_current_vm;
    if (index < 0 || index >= check_seq(s)->len)
        fail(vm, NULL,
             arena_format(vm, "%s: index %d is outside a list of %d",
                          nested ? "TokSeqSeqAt" : "TokSeqAt", index, s->len));
    if (s->nested != nested)
        fail(vm, NULL,
             nested ? "TokSeqSeqAt: the entries are Token *, use TokSeqAt"
                    : "TokSeqAt: the entries are TokenSeq *, use TokSeqSeqAt");
    return s->items[index];
}

// `T` for a typedef, else `struct S`.
Token *cc_struct_type_tokens(VirtualMachine *vm, PendingStruct *p,
                             Token *name) {
    Token head = {}, *cur = &head;
    if (!p->typedef_name)
        cur = copy_token_onto(
            vm, cur,
            renamed_token(vm, name,
                          p->owner->kind == TY_UNION ? "union" : "struct"));
    cur = copy_token_onto(vm, cur, name);
    return finish_list(vm, &head, cur);
}

// One list per function: what comes before the name, the name (`operator` and
// the symbol for an operator), the parameters with what follows them, and the
// body, NULL for a prototype.
TokenSeq *cc_struct_function_seq(VirtualMachine *vm, PendingStruct *p) {
    TokenSeq *all = new_seq(vm);
    for (StructFn *fn = p->fns; fn; fn = fn->next) {
        TokenSeq *one = new_seq(vm);
        seq_add(vm, one, copy_range(vm, fn->start, fn->name), false);
        seq_add(vm, one, copy_range(vm, fn->name, fn->params), false);
        seq_add(vm, one, copy_range(vm, fn->params, fn->body), false);
        seq_add(vm, one,
                equal(fn->body, "{") ? copy_range(vm, fn->body, fn->end) : NULL,
                false);
        seq_add(vm, all, one, true);
    }
    return all;
}

bool cc_struct_function_result(VirtualMachine *vm, TokenSeq *out,
                               PendingStruct *p) {
    if (!out || !cccc_comptime_handle_ok(vm, out, CC_H_TOKEN_SEQ) ||
        out->nested || out->len != 2)
        return false;
    p->out[0] = out->items[0];
    p->out[1] = out->items[1];
    return true;
}

CC_BUILTIN(__builtin_tok_rename, 2);
Token *__builtin_tok_rename(Token *tok, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    if (!tok || tok->kind == TK_EOF)
        fail(vm, NULL, "TokRename: the token list is empty");
    if (!name || !is_identifier_text(name))
        fail(vm, tok, "TokRename: the new spelling is not an identifier");
    return cc_one_token_list(vm, renamed_token(vm, tok, name));
}

CC_BUILTIN(__builtin_tok_seq_new, 0);
TokenSeq *__builtin_tok_seq_new(void) {
    return new_seq(__builtin_current_vm);
}

CC_BUILTIN(__builtin_tok_seq_add, 2);
void __builtin_tok_seq_add(TokenSeq *s, Token *tokens) {
    seq_append(s, tokens, false);
}

CC_BUILTIN(__builtin_tok_seq_add_seq, 2);
void __builtin_tok_seq_add_seq(TokenSeq *s, TokenSeq *inner) {
    seq_append(s, check_seq(inner), true);
}

CC_BUILTIN(__builtin_tok_seq_len, 1);
int __builtin_tok_seq_len(TokenSeq *s) {
    return check_seq(s)->len;
}

CC_BUILTIN(__builtin_tok_seq_at, 2);
Token *__builtin_tok_seq_at(TokenSeq *s, int index) {
    return seq_entry(s, index, false);
}

CC_BUILTIN(__builtin_tok_seq_seq_at, 2);
TokenSeq *__builtin_tok_seq_seq_at(TokenSeq *s, int index) {
    return seq_entry(s, index, true);
}

// --- Matching ----------------------------------------------------------------

static void match_steps(VirtualMachine *vm, struct SyntaxPattern *p,
                        PatStep *steps, int count, int level, TokCursor *c,
                        void **captures);

// What `$x` matched is followed by something the pattern does not allow.
static void hint_wider(VirtualMachine *vm, struct SyntaxAttempt *a,
                       TokCursor *c, PatStep *before) {
    if (before->kind != PAT_TREE)
        return;
    a->hint_at = c->taken;
    a->hint    = arena_format(
        vm, "('$%s' is one token or group; use $%s:expr or $%s... for more)",
        before->text, before->text, before->text);
}

// Values for the captures [first, last) with `level` repetitions around them:
// an empty list for one that repeats further in, else nothing.
static void blank_captures(VirtualMachine *vm, struct SyntaxPattern *p,
                           int first, int last, int level, void **captures) {
    for (int i = first; i < last; i++)
        captures[i] = p->captures[i].depth > level ? new_seq(vm) : NULL;
}

// Rounds are taken while they match. One that fails at its first token ends
// them, and the cursor goes back to before its separator.
static void match_group(VirtualMachine *vm, struct SyntaxPattern *p,
                        PatStep *g, int level, TokCursor *c,
                        void **captures) {
    struct SyntaxAttempt *a       = cc_tooling(vm)->syntax_try;
    bool                  repeats = g->op != '?';
    void                **round   = captures;
    if (repeats) {
        level++;
        round = arena_alloc(&vm->compiler.parser_arena,
                            (p->num_captures + 1) * sizeof(*round));
    }
    for (int n = 0; repeats || !n; n++) {
        TokCursor before = *c;
        if (n && g->sep) {
            if (at_end(c) || !spelled(c->pos, g->sep)) {
                note_miss(a, c, arena_format(vm, "'%s'", g->sep));
                hint_wider(vm, a, c, &g->body[g->count - 1]);
                return;
            }
            advance(c, c->pos->next);
        }
        bool needed = !n && g->op == '+';
        if (spelled_any(c->pos, g->stops, g->num_stops)) {
            if (needed && g->body[0].kind == PAT_TREE) {
                expected(vm, c, "a token or group");
                return;
            }
            if (!needed) {
                *c = before;
                return;
            }
        }
        int start = c->taken;
        blank_captures(vm, p, g->first, g->last, level, round);
        match_steps(vm, p, g->body, g->count, level, c, round);
        if (a->failed) {
            if (needed || c->taken != start)
                return;
            a->failed = false;
            *c        = before;
            return;
        }
        if (repeats)
            for (int i = g->first; i < g->last; i++)
                seq_add(vm, captures[i], round[i],
                        p->captures[i].depth > level);
    }
}

// Runs the steps on `c`, storing each capture by its index. A failure is
// recorded in the attempt.
static void match_steps(VirtualMachine *vm, struct SyntaxPattern *p,
                        PatStep *steps, int count, int level, TokCursor *c,
                        void **captures) {
    struct SyntaxAttempt *a = cc_tooling(vm)->syntax_try;
    for (int i = 0; i < count && !a->failed; i++) {
        PatStep *s = &steps[i];
        Token   *got;
        switch (s->kind) {
            case PAT_LITERAL:
                expect_token(vm, c, s->text);
                if (a->failed && i)
                    hint_wider(vm, a, c, &steps[i - 1]);
                continue;
            case PAT_GROUP:
                match_group(vm, p, s, level, c, captures);
                continue;
            case PAT_TREE:
                got = at_end(c) ? expected(vm, c, "a token or group")
                                : take(vm, c, tree_end(vm, c->pos));
                break;
            case PAT_IDENT:
                got = expect_ident(vm, c);
                break;
            case PAT_LIST:
                got = expect_group(vm, c, "(");
                break;
            case PAT_ARRAY:
                got = expect_group(vm, c, "[");
                break;
            case PAT_BLOCK:
                got = expect_group(vm, c, "{");
                break;
            case PAT_REST:
            case PAT_EXPR:
                got = take_until(vm, c, s->stops, s->num_stops,
                                 s->kind == PAT_EXPR);
                break;
            default:
                got = expect_class(vm, c, s->kind);
                break;
        }
        captures[s->capture] = got;
    }
}

static void **match_pattern(VirtualMachine *vm, struct SyntaxPattern *p,
                            TokCursor *c) {
    struct SyntaxAttempt *a        = cc_tooling(vm)->syntax_try;
    void                **captures = arena_alloc(
        &vm->compiler.parser_arena, (p->num_captures + 1) * sizeof(*captures));
    blank_captures(vm, p, 0, p->num_captures, 0, captures);
    match_steps(vm, p, p->steps, p->count, 0, c, captures);
    if (a->failed) {
        a->message = arena_format(vm, "expected %s",
                                  any_of(vm, a->misses, a->num_misses));
        if (a->hint && a->hint_at == a->missed_at)
            a->message = arena_format(vm, "%s %s", a->message, a->hint);
    }
    return captures;
}

// Steps from `from` to `to`; 0 if it is not ahead of `from`.
static int distance(Token *from, Token *to) {
    int n = 0;
    for (Token *t = from; t; t = t->next, n++) {
        if (t == to)
            return n;
        if (t->kind == TK_EOF)
            break;
    }
    return 0;
}

static noreturn void no_match(Expander *x, Token *site, Token *fail_tok,
                              const char *message, SyntaxReg **cases,
                              int count) {
    VirtualMachine *vm    = x->vm;
    ExpansionFrame *chain = tok_rare(site)->expansion;
    for (int i = count - 1; i >= 0; i--)
        chain = syntax_frame(vm, EXPANSION_SYNTAX_CASE, cases[i], site, chain);
    Token *at                      = copy_token_alone(vm, fail_tok);
    tok_rare_mut(vm, at)->expansion = chain;
    error_tok(vm, at, "no case of syntax macro '%s' matches: %s",
              cases[0]->name, message);
}

// What one use expands to.
typedef struct {
    SyntaxReg *reg;     // the case that matched
    Token     *output;  // NULL: nothing
    Token     *hoisted; // NULL: nothing
    Token     *end;     // first token the use did not consume
    RegionOp  *regions;
} Match;

static struct SyntaxAttempt *new_attempt(VirtualMachine *vm) {
    struct SyntaxAttempt *a =
        arena_alloc(&vm->compiler.parser_arena, sizeof(*a));
    memset(a, 0, sizeof(*a));
    a->depth        = vm->comptime_depth + 1;
    a->callback     = cc_callback_frame();
    a->hoisted_tail = &a->hoisted;
    return a;
}

// Adds the declarations of one run to `*declared`.
static void collect_declared(Token **declared, Token *more) {
    if (!more)
        return;
    while (*declared && (*declared)->kind != TK_EOF)
        declared = &(*declared)->next;
    *declared = more;
}

static Token *check_output(VirtualMachine *vm, SyntaxReg *reg, Token *site,
                           Token *out) {
    if (out && !cccc_comptime_handle_ok(vm, out, CC_H_TOKEN))
        error_tok(vm, site, "%s '%s' did not return a Token list",
                  cc_syntax_what(reg), reg->name);
    return out;
}

// Runs the reader on the call at `use`.
static Match read_use(Expander *x, SyntaxReg *reg, Token *use, Token *site,
                      Token **declared) {
    VirtualMachine *vm = x->vm;
    MacroFn        *pm = cc_syntax_case_fn(vm, reg);

    struct Reader *r = arena_alloc(&vm->compiler.parser_arena, sizeof(*r));
    r->call          = site;
    r->map           = read_pieces(vm, site, true);
    cccc_comptime_handle_add(vm, r, CC_H_READER);

    char *text = cccc_vm_heap_malloc_comptime(vm, (long long)r->map.len + 1);
    if (!text)
        error_tok(vm, site, "out of memory copying reader text");
    memcpy(text, r->map.text, r->map.len + 1);

    struct SyntaxAttempt *a     = new_attempt(vm);
    a->fatal                    = true;
    struct SyntaxAttempt *saved = cc_tooling(vm)->syntax_try;
    cc_tooling(vm)->syntax_try     = a;
    long long    args[]         = {(long long)text, (long long)r};
    CcGeneration generation;
    cc_generation_begin(vm, &generation);
    Token *out = cc_run_syntax_case(vm, pm, reg, site, args, 2);
    collect_declared(declared, cc_generation_end(vm, &generation, site));
    cc_tooling(vm)->syntax_try = saved;

    return (Match){.reg     = reg,
                   .output  = check_output(vm, reg, site, out),
                   .hoisted = finish_list(vm, &a->hoisted, a->hoisted_tail),
                   .end     = use->next};
}

// Tries the cases of the name at `use` in order.
static Match match_use(Expander *x, Token *use, Token *site,
                       Token **declared) {
    VirtualMachine *vm = x->vm;
    SyntaxReg     **cases =
        arena_alloc(&vm->compiler.parser_arena, x->count * sizeof(*cases));
    int count = 0;
    for (int i = 0; i < x->count; i++)
        if (!x->active[i]->reader && equal(use, x->active[i]->name))
            cases[count++] = x->active[i];

    Token      *fail_tok = NULL;
    const char *message  = NULL;
    int         furthest = -1;
    for (int i = 0; i < count; i++) {
        MacroFn   *pm = cc_syntax_case_fn(vm, cases[i]);
        TokCursor *c  = arena_alloc(&vm->compiler.parser_arena, sizeof(*c));
        *c            = (TokCursor){.pos = use->next, .last = site};
        cccc_comptime_handle_add(vm, c, CC_H_TOK_CURSOR);

        struct SyntaxAttempt *a = new_attempt(vm);
        a->cursor               = c;

        struct SyntaxAttempt *saved = cc_tooling(vm)->syntax_try;
        cc_tooling(vm)->syntax_try     = a;

        struct SyntaxPattern *p        = cases[i]->compiled;
        long long             cursor   = (long long)c;
        long long            *args     = &cursor;
        int                   argcount = 1;
        if (p) {
            int depth       = a->depth;
            a->depth        = -1;
            void **captures = match_pattern(vm, p, c);
            a->depth        = depth;

            // The captures go to the parameters of the same names.
            argcount = p->num_captures;
            args     = arena_alloc(&vm->compiler.parser_arena,
                                   argcount * sizeof(*args));
            int k    = 0;
            for (Type *param          = pm->compiled_fn->ty->params;
                 !a->failed && param; param = param->next, k++) {
                int i = cc_syntax_capture_index(p, param->param_name);
                if (!p->captures[i].depth)
                    cccc_comptime_handle_add(vm, captures[i], CC_H_TOKEN);
                args[k] = (long long)captures[i];
            }
        }
        Token *out = NULL;
        if (!a->failed) {
            CcGeneration generation;
            cc_generation_begin(vm, &generation);
            out = cc_run_syntax_case(vm, pm, cases[i], site, args, argcount);
            collect_declared(declared,
                             cc_generation_end(vm, &generation, site));
        }
        cc_tooling(vm)->syntax_try = saved;

        if (a->failed) {
            int got = distance(use, a->fail_pos);
            if (got > furthest) {
                furthest = got;
                fail_tok = a->fail_tok;
                message  = a->message;
            }
            continue;
        }
        return (Match){.reg     = cases[i],
                       .output  = check_output(vm, cases[i], site, out),
                       .hoisted = finish_list(vm, &a->hoisted, a->hoisted_tail),
                       .end     = c->pos};
    }
    no_match(x, site, fail_tok ? fail_tok : site, message, cases, count);
}

// The `end` marker that closes the block `begin` opens.
static Token *block_end(Expander *x, Token *begin) {
    VirtualMachine *vm  = x->vm;
    SyntaxReg      *reg = tok_lit(begin)->pragma->reg;
    int             nested = 0, depth = 0;
    for (Token *t = begin->next; t && t->kind != TK_EOF; t = t->next) {
        if (t->kind == TK_PRAGMA && tok_lit(t)->pragma->reg == reg) {
            if (tok_lit(t)->pragma->edge == PRAGMA_BEGIN) {
                nested++;
                continue;
            }
            if (nested--)
                continue;
            if (depth || t->file != begin->file)
                break;
            return t;
        }
        if (closer_of(t))
            depth++;
        else if (is_closer(t) && --depth < 0)
            break;
    }
    error_tok(vm, begin,
              "'#pragma %s begin' needs a matching end in the same file, with "
              "balanced brackets between them",
              reg->name);
}

// Runs the handler on the marker at `use`.
static Match run_pragma(Expander *x, SyntaxReg *reg, Token *use, Token *site,
                        Token **declared) {
    VirtualMachine *vm  = x->vm;
    PragmaUse      *pu  = tok_lit(use)->pragma;
    Token          *end = use->next;
    if (pu->edge == PRAGMA_END)
        error_tok(vm, site, "'#pragma %s end' without a begin", reg->name);
    MacroFn *pm = cc_syntax_case_fn(vm, reg);

    TokCursor *c = arena_alloc(&vm->compiler.parser_arena, sizeof(*c));
    *c           = (TokCursor){.pos = pu->args, .last = site};
    cccc_comptime_handle_add(vm, c, CC_H_TOK_CURSOR);
    long long args[2] = {(long long)c};
    int       count   = 1;
    if (pu->edge == PRAGMA_BEGIN) {
        Token *close = block_end(x, use);
        Token *body  = copy_range(vm, use->next, close);
        cccc_comptime_handle_add(vm, body, CC_H_TOKEN);
        args[count++] = (long long)body;
        end           = close->next;
    }

    struct SyntaxAttempt *a     = new_attempt(vm);
    a->fatal                    = true;
    a->cursor                   = c;
    a->line_pragma              = pu->edge == PRAGMA_LINE;
    a->block_begin              = pu->edge == PRAGMA_BEGIN ? site : NULL;
    a->region_tail              = &a->region_ops;
    struct SyntaxAttempt *saved = cc_tooling(vm)->syntax_try;
    cc_tooling(vm)->syntax_try     = a;
    CcGeneration generation;
    cc_generation_begin(vm, &generation);
    Token *out = cc_run_syntax_case(vm, pm, reg, site, args, count);
    collect_declared(declared, cc_generation_end(vm, &generation, site));
    cc_tooling(vm)->syntax_try = saved;

    return (Match){.reg     = reg,
                   .output  = check_output(vm, reg, site, out),
                   .hoisted = finish_list(vm, &a->hoisted, a->hoisted_tail),
                   .regions = a->region_ops,
                   .end     = end};
}

static void carry_region(VirtualMachine *vm, CcRegionCarry *carry,
                         const char *name, bool on);

// Whether two tokens are used in one file. The units of a `:load`-ed file each
// have a File of their own, which nothing included.
static bool same_file(const Token *a, const Token *b) {
    const File *x = cc_token_used_in(a), *y = cc_token_used_in(b);
    return x == y || (!x->included_by && !y->included_by);
}

// Applies a line pragma's region operations to what follows it in its file.
static void apply_region_ops(Expander *x, RegionOp *ops, Token *rest,
                             Token *site) {
    VirtualMachine *vm = x->vm;
    RegionOp       *set = NULL; // the final value of each name it changed
    for (RegionOp *op = ops; op; op = op->next) {
        RegionOp *now = set;
        while (now && strcmp(now->name, op->name))
            now = now->next;
        bool on = now ? now->on : cc_region_on(site, op->name);
        if (op->kind == REGION_PUSH) {
            RegionOp *push = arena_alloc(&vm->compiler.parser_arena,
                                         sizeof(*push));
            *push          = (RegionOp){.name = op->name, .on = on,
                                        .site = site, .next = x->saved};
            x->saved       = push;
            continue;
        }
        if (op->kind == REGION_POP) {
            RegionOp **pushed = &x->saved;
            while (*pushed && (strcmp((*pushed)->name, op->name) ||
                               !same_file((*pushed)->site, site)))
                pushed = &(*pushed)->next;
            if (!*pushed)
                error_tok(vm, site,
                          "nothing to pop: no '%s' region was pushed in this "
                          "file",
                          op->name);
            on      = (*pushed)->on;
            *pushed = (*pushed)->next;
        } else {
            on = op->on;
        }
        if (!now) {
            now  = arena_alloc(&vm->compiler.parser_arena, sizeof(*now));
            *now = (RegionOp){.name = op->name, .next = set};
            set  = now;
        }
        now->on = on;
    }
    CcRegionCarry *carry = &cc_tooling(vm)->regions;
    bool keep = carry->on && !cc_token_used_in(site)->included_by;
    if (keep)
        carry->saved = x->saved;
    for (; set; set = set->next) {
        cc_region_stamp(vm, rest, NULL, set->name, set->on,
                        cc_region_id(site, set->name), site, NULL);
        if (keep)
            carry_region(vm, carry, set->name, set->on);
    }
}

// `more` of the file is to come, but not of the headers it includes.
static void reject_open_push(VirtualMachine *vm, const RegionOp *saved,
                             bool more) {
    for (; saved; saved = saved->next)
        if (!more || cc_token_used_in(saved->site)->included_by)
            error_tok(vm, saved->site,
                      "this push of the '%s' region is never popped in its "
                      "file",
                      saved->name);
}

void cc_end_carried_regions(VirtualMachine *vm) {
    reject_open_push(vm, cc_tooling(vm)->regions.saved, false);
}

// Lists are replaced, never changed, so a failed unit can put the old back.
static void carry_region(VirtualMachine *vm, CcRegionCarry *carry,
                         const char *name, bool on) {
    RegionOp *head = arena_alloc(&vm->compiler.parser_arena, sizeof(*head));
    *head          = (RegionOp){.name = name, .on = on};
    RegionOp *tail = head;
    for (RegionOp *r = carry->values; r; r = r->next) {
        if (!strcmp(r->name, name))
            continue;
        RegionOp *copy = arena_alloc(&vm->compiler.parser_arena,
                                     sizeof(*copy));
        *copy      = *r;
        copy->next = NULL;
        tail->next = copy;
        tail       = copy;
    }
    carry->values = head;
}

// Puts a unit of a `:load`-ed file in the regions its earlier units left on,
// not the headers it includes.
static void resume_regions(Expander *x, Token *tok) {
    CcRegionCarry *carry = &cc_tooling(x->vm)->regions;
    x->saved             = carry->saved;
    Token *own = tok;
    while (own && own->kind != TK_EOF && cc_token_used_in(own)->included_by)
        own = own->next;
    if (!own)
        return;
    for (RegionOp *r = carry->values; r; r = r->next)
        cc_region_stamp(x->vm, tok, NULL, r->name, r->on, 0, NULL, own);
}

static int by_loc(const void *a, const void *b) {
    const char *x = (*(Token *const *)a)->loc;
    const char *y = (*(Token *const *)b)->loc;
    return x < y ? -1 : x > y;
}

static Token *find_copy_source(Token **consumed, int n, Token *tok) {
    Token **found = bsearch(&tok, consumed, n, sizeof(Token *), by_loc);
    return found ? *found : NULL;
}

// Turns what a macro returned into stream tokens: a private copy, expanded with
// the input's macros and marked as coming out of the use at `site`. Tokens
// copied from the consumed source keep their place; the rest are reported at the
// use.
static Token *prepare_output(Expander *x, Token *list, Token *site,
                             ExpansionFrame *frame, Token **consumed, int n) {
    VirtualMachine *vm = x->vm;
    if (!list || list->kind == TK_EOF)
        return NULL;

    Token  head = {0};
    Token *cur  = &head;
    for (Token *t = list; t->kind != TK_EOF; t = t->next) {
        cur = copy_token_onto(vm, cur, t);
        if (!cur->origin && !find_copy_source(consumed, n, cur))
            cur->origin = site; // where __LINE__ points
    }
    list = finish_list(vm, &head, cur);

    HashMap *table = x->input >= 0 &&
                             x->input < vm->compiler.input_macro_count &&
                             vm->compiler.input_macros[x->input].buckets
                         ? &vm->compiler.input_macros[x->input]
                         : NULL;
    // Swapped, so each map has one owner if an error leaves from here.
    HashMap live;
    if (table) {
        live                = vm->compiler.macros;
        vm->compiler.macros = *table;
        *table              = live;
    }
    list = cc_expand_macros_only(vm, list);
    cc_join_adjacent_raw_text(vm, list);
    if (table) {
        live                = *table;
        *table              = vm->compiler.macros;
        vm->compiler.macros = live;
    }
    if (list->kind == TK_EOF)
        return NULL;

    for (Token *t = list; t->kind != TK_EOF; t = t->next) {
        TokenRare *rare = tok_rare_mut(vm, t);
        rare->expansion = frame;
        Token *source   = find_copy_source(consumed, n, t);
        if (source) {
            t->line_no    = source->line_no;
            t->line_delta = source->line_delta;
            t->line_final = source->line_final;
            t->filename   = source->filename;
            // A region the handler marked outlives the source's state.
            const CcRegion *marked = tok_state(t)->regions;
            t->state = cc_region_state(vm, tok_state(source),
                                       marked ? marked
                                              : tok_state(source)->regions);
        } else {
            rare->src_site = site;
        }
    }
    return list;
}

static Token *last_token(Token *list) {
    while (list->next->kind != TK_EOF)
        list = list->next;
    return list;
}

static void walk(Expander *x, Token *dummy);

// Puts `list` in front of the declaration being walked.
static void insert_before_declaration(Token *list, Token **prev,
                                      Token **decl_prev) {
    Token *tail = list;
    while (tail->next && tail->next->kind != TK_EOF)
        tail = tail->next;
    tail->next         = (*decl_prev)->next;
    (*decl_prev)->next = list;
    if (*prev == *decl_prev)
        *prev = tail;
    *decl_prev = tail;
}

// Expands the use of `reg` after `*prev`. The first token of the use is
// overwritten, so pointers to where it started stay good; the walk resumes
// there. Hoisted tokens and the declarations of built definitions go in front of
// the declaration, after `*decl_prev`.
static void expand_use(Expander *x, SyntaxReg *reg, Token **prev,
                       Token **decl_prev) {
    VirtualMachine *vm   = x->vm;
    Token          *use  = (*prev)->next;
    Token          *site = copy_token_alone(vm, use);
    const char     *what = cc_syntax_what(reg);
    if (cc_tooling(vm)->no_comptime)
        error_tok(vm, site, "'%s' is a %s and -fno-comptime is set", reg->name,
                  what);

    int depth = 0;
    for (ExpansionFrame *f = tok_rare(site)->expansion; f; f = f->parent)
        depth += f->kind == EXPANSION_SYNTAX_MACRO ||
                 f->kind == EXPANSION_READER || f->kind == EXPANSION_PRAGMA;
    if (depth >= SYNTAX_DEPTH_LIMIT)
        error_tok(vm, site, "%s expansion too deep", what);

    Token *declared = NULL;
    Match  m        = reg->ns ? run_pragma(x, reg, use, site, &declared)
                      : reg->reader
                          ? read_use(x, reg, use, site, &declared)
                          : match_use(x, use, site, &declared);
    x->changed      = true;

    int n = 0;
    for (Token *t = use; t != m.end; t = t->next)
        n++;
    Token **consumed =
        arena_alloc(&vm->compiler.parser_arena, n * sizeof(*consumed));
    int i = 0;
    for (Token *t = use; t != m.end; t = t->next)
        consumed[i++] = t == use ? site : t;
    qsort(consumed, n, sizeof(*consumed), by_loc);

    ExpansionFrame *frame = syntax_frame(
        vm, cc_syntax_expansion(m.reg), m.reg,
        site, tok_rare(site)->expansion);
    Token *output =
        prepare_output(x, m.output, site, frame, consumed, n);
    Token *hoisted =
        prepare_output(x, m.hoisted, site, frame, consumed, n);
    // What a use generates belongs to the regions it is written in.
    cc_region_inherit(vm, output, NULL, site);
    cc_region_inherit(vm, hoisted, NULL, site);

    // A registration that follows a consumed token now follows the output.
    Token *last = output ? last_token(output) : NULL;
    for (SyntaxReg *r = vm->compiler.syntax_regs; r; r = r->next) {
        if (r->seen || r->input != x->input || !r->after)
            continue;
        for (Token *t = use; t != m.end; t = t->next) {
            if (r->after != t)
                continue;
            if (!output)
                activate(x, r);
            else
                r->after = last == output ? use : last;
            break;
        }
        // `end` moves into `use` when there is no output.
        if (!output && r->after == m.end)
            r->after = use;
    }

    if (output) {
        if (last == output) {
            token_assign(vm, use, output);
            use->next = m.end;
        } else {
            last->next = m.end;
            token_assign(vm, use, output);
        }
    } else {
        token_assign(vm, use, m.end);
    }
    if (m.regions)
        apply_region_ops(x, m.regions, (*prev)->next, site);

    if (hoisted) {
        Token dummy = {.next = hoisted};
        walk(x, &dummy);
        if (dummy.next && dummy.next->kind != TK_EOF)
            insert_before_declaration(dummy.next, prev, decl_prev);
    }
    if (declared)
        insert_before_declaration(declared, prev, decl_prev);
}

// `t` past the directives kept in front of a declaration.
static Token *skip_directives(Token *t) {
    while (t->at_bol && equal(t, "#"))
        do
            t = t->next;
        while (t->kind != TK_EOF && !t->at_bol);
    return t;
}

// Expands every use in the list after `dummy`, and indexes each declaration for
// comptime lookups once it is expanded.
static void walk(Expander *x, Token *dummy) {
    Token *prev      = dummy;
    Token *decl_prev = dummy; // the token before the top-level declaration
    int    depth     = 0;
    Token *eq        = NULL;
    Token *body      = NULL; // '{' of the function body being walked
    bool   suffix    = false; // only attributes since a ')'
    while (prev->next && prev->next->kind != TK_EOF) {
        Token *t = prev->next;
        activate_at_start(x, t);
        if (t->kind == TK_PRAGMA) {
            expand_use(x, tok_lit(t)->pragma->reg, &prev, &decl_prev);
            continue;
        }
        // A directive kept in the stream is not code.
        if (t->at_bol && equal(t, "#")) {
            do {
                prev = prev->next;
                activate_after(x, prev);
            } while (prev->next->kind != TK_EOF && !prev->next->at_bol);
            continue;
        }
        SyntaxReg *reg = find_active(x, t);
        if (reg) {
            expand_use(x, reg, &prev, &decl_prev);
            continue;
        }

        bool boundary = false;
        if (depth == 0 && equal(t, "[") && equal(t->next, "["))
            suffix |= equal(prev, ")");
        else if (depth == 0 && !equal(t, "[") && !equal(t, "]") &&
                 !equal(t, "{"))
            suffix = false;
        if (closer_of(t)) {
            if (depth == 0 && equal(t, "{") && !eq && prev != dummy &&
                (equal(prev, ")") || suffix)) {
                body = t;
                cc_comptime_index_decl(
                    x->vm, skip_directives(decl_prev->next), t, NULL, true);
            }
            depth++;
        } else if (is_closer(t)) {
            if (depth > 0)
                depth--;
            if (depth == 0 && body && equal(t, "}")) {
                cc_comptime_index_body(x->vm, body, t);
                boundary = true;
            }
        } else if (depth == 0) {
            if (!eq && equal(t, "="))
                eq = t;
            if (equal(t, ";")) {
                cc_comptime_index_decl(
                    x->vm, skip_directives(decl_prev->next), t, eq, false);
                boundary = true;
            }
        }
        if (boundary) {
            decl_prev = t;
            eq        = NULL;
            body      = NULL;
            suffix    = false;
        }
        prev = t;
        activate_after(x, t);
    }
}

// Expands the uses in `*tok`, the tokens of `input`. In a session, the
// registrations before `own` (the stream's first; NULL: it made none) are
// active from the start.
static void expand_input(VirtualMachine *vm, int input, Token **tok,
                         bool session, SyntaxReg *own) {
    int  regs = 0;
    bool any  = false;
    for (SyntaxReg *r = vm->compiler.syntax_regs; r; r = r->next) {
        regs++;
        any |= cc_syntax_reg_applies(r, input);
        if (r->pattern && !r->compiled)
            r->compiled = compile_pattern(vm, r);
    }
    for (SyntaxReg *r = vm->compiler.pragma_regs; r; r = r->next)
        any |= cc_syntax_reg_applies(r, input);
    if (!any || !*tok)
        return;

    Expander x = {
        .vm     = vm,
        .input  = input,
        .active = arena_alloc(&vm->compiler.parser_arena,
                              regs * sizeof(SyntaxReg *)),
    };
    SyntaxReg *r = vm->compiler.syntax_regs;
    for (; session && r && r != own; r = r->next)
        if (cc_syntax_reg_applies(r, input))
            activate(&x, r);
    vm->compiler.comptime.cur_input = input;
    if (session && cc_tooling(vm)->regions.on)
        resume_regions(&x, *tok);
    Token dummy            = {.next = *tok};
    walk(&x, &dummy);
    *tok = dummy.next;
    reject_open_push(vm, x.saved, session && cc_tooling(vm)->regions.on);

    for (; r; r = r->next)
        if (cc_syntax_reg_applies(r, input) && !r->seen && r->after)
            error_tok(vm, r->def_tok,
                      "internal error: syntax macro '%s' never took effect",
                      r->name);
    if (x.changed)
        cc_join_adjacent_literals(vm, *tok);
}

void cc_expand_syntax_macros(VirtualMachine *vm, Token **input_tokens,
                             int count) {
    for (int fi = 0; fi < count; fi++)
        expand_input(vm, fi, &input_tokens[fi], false, NULL);
}

void cc_expand_syntax_session(VirtualMachine *vm, int input, Token **tok,
                              SyntaxReg *own) {
    for (SyntaxReg *r = own; r; r = r->next)
        if (!r->after)
            r->first = *tok;
    expand_input(vm, input, tok, true, own);
}
