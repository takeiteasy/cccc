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

// The comptime token API: Tokenize and cursors over token lists.

#include "./internal.h"

#define CCCC_REFLECTION_PROTOTYPES_ONLY
#define __CCCC_TAG(n) n
#include "../include/cccc/reflection.h"

struct TokCursor {
    Token *pos;
    Token *last; // last token taken, for errors at the end of a list
};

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

// [from, to) as a list of its own.
static Token *copy_range(VirtualMachine *vm, Token *from, Token *to) {
    Token  head = {0};
    Token *cur  = &head;
    for (Token *t = from; t != to; t = t->next) {
        Token *copy = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
        token_assign(vm, copy, t);
        cur = cur->next = copy;
    }
    if (cur == &head)
        return NULL;

    Token *eof = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, eof, cur);
    eof->kind             = TK_EOF;
    eof->loc             += eof->len;
    eof->len              = 0;
    eof->lit              = NULL;
    eof->at_bol           = false;
    eof->has_space        = false;
    eof->next             = NULL;
    cur->next             = eof;

    head.next->at_bol     = false;
    head.next->has_space  = false;
    return head.next;
}

// An error with no token of its own points at the macro call.
static noreturn void fail(VirtualMachine *vm, Token *tok, const char *message) {
    if (!tok)
        tok = vm->compiler.macro_call_tok;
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

// TODO(#27): a failed expect becomes a non-match once case dispatch lands.
static noreturn void expected(VirtualMachine *vm, TokCursor *c,
                              const char *what) {
    cursor_error(vm, c, arena_format(vm, "expected %s", what));
}

// Takes [c->pos, end) and returns a copy of it.
static Token *take(VirtualMachine *vm, TokCursor *c, Token *end) {
    Token *copy = copy_range(vm, c->pos, end);
    while (c->pos != end) {
        c->last = c->pos;
        c->pos  = c->pos->next;
    }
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

CC_BUILTIN(__builtin_tok_tokenize, 1);
Token *__builtin_tok_tokenize(const char *src) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !src)
        return NULL;
    Token *tok = tokenize_string(vm, "<cccc Tokenize>", src);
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
    c->pos       = tokens;
    c->last      = NULL;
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
    if (!vm)
        return NULL;
    if (classify(check_cursor(c)->pos) != TOKEN_IDENT)
        expected(vm, c, "an identifier");
    return take(vm, c, c->pos->next);
}

CC_BUILTIN(__builtin_tok_expect_punct, 2);
Token *__builtin_tok_expect_punct(TokCursor *c, const char *punct) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !punct)
        return NULL;
    if (classify(check_cursor(c)->pos) != TOKEN_PUNCT ||
        !spelled(c->pos, punct))
        expected(vm, c, arena_format(vm, "'%s'", punct));
    if (closer_of(c->pos))
        tree_end(vm, c->pos); // only a closed group can be entered
    return take(vm, c, c->pos->next);
}

CC_BUILTIN(__builtin_tok_expect_group, 2);
Token *__builtin_tok_expect_group(TokCursor *c, const char *open) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !open)
        return NULL;
    if (!check_cursor(c)->pos || !closer_of(c->pos) || !equal(c->pos, open))
        expected(vm, c, arena_format(vm, "'%s'", open));
    return take(vm, c, tree_end(vm, c->pos));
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
