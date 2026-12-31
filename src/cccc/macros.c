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

// Macro compilation and execution subsystem
// Compiles [[cccc::comptime]] / __attribute__((comptime)) functions and expands
// macro calls in the AST

#include "serialize_internal.h"
#include "ast_walk.h"
#include "bytecode.h"
#include "debug.h"
#include "lang.h"
#include "codegen.h"
#include "vm_runtime.h"
#include "host.h"
#include "tooling.h"
#include "tooling.h"
#include "./parse_internal.h" // find_tag_in_current_scope, buffalo tracker

// Prototypes for the comptime builtins registered below (CC_BUILTIN).
#define CCCC_REFLECTION_PROTOTYPES_ONLY
#define __CCCC_TAG(n) n
#include "../include/cccc/reflection.h"
#include "comptime_policy.h"

// `call` moved to the comptime source line that holds the instruction before
// `pc`; `call` itself when no line is known.
static Token *site_tok_at(VirtualMachine *vm, Token *call, Pc pc) {
    File *file;
    int   line, col;
    if (!call || pc <= 0 ||
        !cc_get_source_location(vm, pc - 1, &file, &line, &col) || !file)
        return call;
    char *at = file->contents;
    for (int n = 1; n < line && *at; at++)
        n += *at == '\n';
    Token *tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, tok, call);
    tok->next       = NULL;
    tok->file       = file;
    tok->filename   = file->display_name;
    tok->loc        = at + col - 1;
    tok->len        = 1;
    tok->line_no    = line;
    tok->col_no     = col;
    tok->line_delta = file->line_delta;
    return tok;
}

Token *cc_comptime_site_tok(VirtualMachine *vm) {
    return site_tok_at(vm, vm->compiler.comptime.macro_call_tok, vm->pc);
}

Token *cc_comptime_fault_tok(VirtualMachine *vm, Token *call) {
    return site_tok_at(vm, call, vm->runtime_fault_pc);
}

CC_BUILTIN(__builtin_ast_vararg_count, 0);
int __builtin_ast_vararg_count(void) {
    VirtualMachine *vm = __builtin_current_vm;
    return vm ? vm->compiler.comptime.macro_vararg_count : 0;
}

CC_BUILTIN(__builtin_ast_vararg_at, 1);
Node *__builtin_ast_vararg_at(int index) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    if (cc_tooling(vm)->macro_vararg_string_mode)
        error_tok(vm, cc_comptime_site_tok(vm),
                  "VarargAt is only valid for inline AST macros");
    if (index < 0 || index >= vm->compiler.comptime.macro_vararg_count)
        error_tok(vm, cc_comptime_site_tok(vm),
                  "VarargAt index %d out of range (count %d)", index,
                  vm->compiler.comptime.macro_vararg_count);
    return cc_tooling(vm)->macro_vararg_nodes[index];
}

CC_BUILTIN_NODES(__builtin_ast_varargs_as_array, 0);
Node **__builtin_ast_varargs_as_array(void) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    if (cc_tooling(vm)->macro_vararg_string_mode)
        error_tok(vm, cc_comptime_site_tok(vm),
                  "VarargAsArray is only valid for inline AST macros");
    if (vm->compiler.comptime.macro_vararg_count == 0)
        return NULL;
    return cc_tooling(vm)->macro_vararg_nodes;
}

CC_BUILTIN_CSTR(__builtin_ast_vararg_str_at, 1);
const char *__builtin_ast_vararg_str_at(int index) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    if (!cc_tooling(vm)->macro_vararg_string_mode)
        error_tok(
            vm, cc_comptime_site_tok(vm),
            "VarargStrAt is only valid for global-generation string macros");
    if (index < 0 || index >= vm->compiler.comptime.macro_vararg_count)
        error_tok(vm, cc_comptime_site_tok(vm),
                  "VarargStrAt index %d out of range (count %d)", index,
                  vm->compiler.comptime.macro_vararg_count);
    return cc_tooling(vm)->macro_vararg_strs[index];
}

CcBuiltin *cc_builtins;

// Register reflection API functions as FFI
static void register_reflection_ffi(VirtualMachine *vm) {
    for (CcBuiltin *b = cc_builtins; b; b = b->next) {
        if (b->variadic)
            cc_register_variadic_cfunc(vm, b->name, b->fn, b->nargs,
                                       b->returns_double);
        else
            cc_register_cfunc(vm, b->name, b->fn, b->nargs, b->returns_double);
    }
}

static void init_vm_segments_for_macros(VirtualMachine *vm);
static Node *transform_node(VirtualMachine *vm, Node *node, int depth,
                            bool stmt_pos);

static Token *copy_macro_token(VirtualMachine *vm, Token *tok) {
    Token *copy  = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, copy, tok);
    copy->next   = NULL;
    copy->origin = tok;
    return copy;
}

// Every chunk spliced into the synthesized
// comptime program (a routed #include/#define line, a macro prototype, a
// macro body, a stripped declaration, a scope marker, the trailing EOF) is a
// genuine file-scope construct in that program and so genuinely begins a
// line. copy_macro_token() otherwise preserves the source token's at_bol
// verbatim, which is only correct *within* a chunk copied from one
// contiguous run of original tokens -- the token immediately following an
// appended chunk can carry at_bol=false from its own original context (e.g.
// a `[[cccc::comptime]] void t(void) { ... }` written on one line). Without
// forcing the boundary, preprocess2()'s skip_line()/copy_line() (which scan
// forward "while (!tok->at_bol)" to find the end of a directive line) walk
// straight through the chunk boundary, off the end of the synthesized list,
// and dereference NULL -- or, on a multi-line body, walk past a
// TK_MACRO_SCOPE_PUSH/POP marker and desync the isolation stack.
static Token *copy_macro_token_bol(VirtualMachine *vm, Token *tok) {
    Token *copy  = copy_macro_token(vm, tok);
    copy->at_bol = true;
    return copy;
}

static Token *new_macro_punct(VirtualMachine *vm, char *str, Token *tmpl) {
    Token *tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    memset(tok, 0, sizeof(Token));
    tok->kind = TK_PUNCT;
    tok->loc  = str;
    tok->len  = strlen(str);
    if (tmpl) {
        tok->file     = tmpl->file;
        tok->filename = tmpl->filename;
        tok->line_no  = tmpl->line_no;
        tok->line_final = tmpl->line_final;
        tok->col_no   = tmpl->col_no;
    }
    return tok;
}

static Token *new_macro_eof(VirtualMachine *vm, Token *tmpl) {
    Token *tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    memset(tok, 0, sizeof(Token));
    tok->kind   = TK_EOF;
    tok->at_bol = true;
    if (tmpl) {
        tok->loc      = tmpl->loc;
        tok->len      = tmpl->len;
        tok->file     = tmpl->file;
        tok->filename = tmpl->filename;
        tok->line_no  = tmpl->line_no;
        tok->line_final = tmpl->line_final;
        tok->col_no   = tmpl->col_no;
    }
    return tok;
}

// Synthesize a marker token consumed by preprocess2 to snapshot/restore
// vm->compiler.macros around a single comptime function body's tokens,
// isolating its #define/#undef from sibling comptime functions.
static Token *new_macro_scope_marker(VirtualMachine *vm, TokenKind kind,
                                     Token *tmpl) {
    Token *tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    memset(tok, 0, sizeof(Token));
    tok->kind   = kind;
    tok->loc    = "";
    tok->len    = 0;
    tok->at_bol = true;
    if (tmpl) {
        tok->file     = tmpl->file;
        tok->filename = tmpl->filename;
        tok->line_no  = tmpl->line_no;
        tok->line_final = tmpl->line_final;
        tok->col_no   = tmpl->col_no;
    }
    return tok;
}

// Whether braces other than the body's appear outside parentheses.
static bool defines_return_type(Token *tok) {
    int parens = 0;
    for (; tok && tok->kind != TK_EOF; tok = tok->next) {
        if (equal(tok, "("))
            parens++;
        else if (equal(tok, ")"))
            parens--;
        else if (parens == 0 && equal(tok, "{"))
            break;
    }
    for (int depth = 0; tok && tok->kind != TK_EOF; tok = tok->next) {
        if (equal(tok, "{"))
            depth++;
        else if (equal(tok, "}") && --depth == 0)
            return tok->next && tok->next->kind != TK_EOF;
    }
    return false;
}

static Token *append_macro_prototype(VirtualMachine *vm, Token *cur,
                                     Token *def) {
    // A type defined in the return type cannot be declared twice, so such a
    // function is visible only after its definition, as in C.
    if (defines_return_type(def))
        return cur;
    Token *last  = def;
    bool   first = true;
    for (Token *tok = def; tok && tok->kind != TK_EOF; tok = tok->next) {
        last = tok;
        if (equal(tok, "{"))
            break;
        cur = cur->next =
            first ? copy_macro_token_bol(vm, tok) : copy_macro_token(vm, tok);
        first = false;
    }
    cur = cur->next = new_macro_punct(vm, ";", last);
    return cur;
}

static Token *append_token_list(VirtualMachine *vm, Token *cur, Token *tokens) {
    bool first = true;
    for (Token *tok = tokens; tok && tok->kind != TK_EOF; tok = tok->next) {
        cur = cur->next =
            first ? copy_macro_token_bol(vm, tok) : copy_macro_token(vm, tok);
        first = false;
    }
    return cur;
}

static Token *find_matching_brace(Token *tok) {
    int depth = 0;
    for (Token *t = tok; t && t->kind != TK_EOF; t = t->next) {
        if (equal(t, "{"))
            depth++;
        else if (equal(t, "}")) {
            depth--;
            if (depth == 0)
                return t;
        }
    }
    return NULL;
}

static bool starts_file_scope_call(Token *tok) {
    return tok && tok->kind == TK_IDENT && tok->next && equal(tok->next, "(");
}

// a file-scope declaration is forwarded to the comptime pass if it
// comes from the primary source file, OR from any file that itself defines
// a comptime entity: a [[cccc::comptime]] function, captured in macro_fns,
// or a [[cccc::comptime]] variable, captured in comptime_vars. Narrower than
// "any file with comptime-related syntax in it" — a #pragma cccc comptime
// begin/end block containing only a typedef, or a [[cccc::comptime]] typedef,
// declares a type rather than a comptime function or variable and does not
// widen the allowed set on its own (see docs/macros.md's "Pre-parse macro
// declaration context" section for the exact rule stated in prose).
// Rule: a comptime function or variable can always see the declarations
// written alongside it in its own file, regardless of #include depth —
// #include is textual, so a call to it made from a file that #includes it
// must behave identically to one appended directly to that file. This is
// deliberately narrower than "any non-system header": declarations in a
// third file that defines no comptime code of its own still need a shared block
// to reach the comptime pass, matching isolation intent.
// A reload tokenizes the primary file again, into a new File whose name may
// spell the path differently.
static bool in_primary_file(VirtualMachine *vm, const File *f) {
    const File *p = vm->compiler.primary_file;
    return p && f &&
           (f == p || !strcmp(cc_canonical_path_key(vm, f->name),
                              cc_canonical_path_key(vm, p->name)));
}

static bool comptime_ctx_file_allowed(VirtualMachine *vm,
                                      const char     *filename) {
    if (!filename)
        return false;
    if (vm->compiler.primary_file &&
        strcmp(filename, vm->compiler.primary_file->display_name) == 0)
        return true;
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next) {
        if (pm->body_tokens && pm->body_tokens->filename &&
            strcmp(filename, pm->body_tokens->filename) == 0)
            return true;
    }
    for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next) {
        if (cv->decl_tokens && cv->decl_tokens->filename &&
            strcmp(filename, cv->decl_tokens->filename) == 0)
            return true;
    }
    return false;
}

// true if every token strictly between `eq` (the top-level '=') and
// `semi` (the terminating ';') is a literal, punctuator, or keyword --
// never a bare identifier. Tokens here are already macro-expanded (this
// runs on the same preprocessed streams cc_execute_inline_macros hands to
// expand_comptime_program), so ordinary object-like #define constants
// and NULL are already gone by this point; a surviving TK_IDENT means a
// function call, another global, an enum constant, or a typedef-name cast,
// none of which are safely resolvable inside the isolated comptime
// program, so such initializers are rejected rather than guessed at.
static bool initializer_is_self_contained(Token *eq, Token *semi) {
    for (Token *t = eq->next; t && t != semi; t = t->next) {
        if (t->kind == TK_IDENT)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------
// demand-driven comptime declaration index.
//
// Earlier revisions of this file took an eager, file-scoped
// snapshot of "safe" file-scope declarations up front and prepended it to
// every comptime program, filtered by a file-identity heuristic (forward a
// declaration only from the primary source file, or from a file that
// itself defines comptime code). That eager prelude is gone: this index
// instead records WHERE each file-scope declaration lives in the
// preprocessed runtime streams, keyed by the name(s) it declares, and
// resolves nothing until the comptime parse actually asks for a name it
// can't find (is_typename/find_tag/primary()'s hooks in src/parse.c, via
// cc_comptime_resolve_typename/_tag/_var below). Cost is now proportional
// to what comptime code actually references, and a third file that defines
// no comptime code of its own no longer needs a shared block just to be
// visible.
//
// System headers are excluded from the index: comptime sees one only through
// an include inside a comptime or shared block.
// ---------------------------------------------------------------------

typedef enum {
    CDK_TYPEDEF,
    CDK_TAG,
    CDK_OBJECT,
    CDK_PROTO,
    CDK_ENUM_CONST,
} ComptimeDeclKind;

typedef enum {
    CD_NEW,
    CD_IN_PROGRESS,
    CD_RETRY,
    CD_DONE,
    CD_FAILED,
} ComptimeDeclState;

// One file-scope declaration *statement*. It may be reachable under several
// names -- a tag name and one or more typedef/object declarator names can
// all name the SAME statement (e.g. `typedef struct Foo { ... } Foo, *FooP;`
// registers "Foo" as a tag, "Foo" as a typedef, and "FooP" as a typedef, all
// pointing here). State lives on the shared statement, not per name, so
// splicing via any one of its names parses the statement exactly once --
// this is what makes it safe to register a tag-with-body and its trailing
// declarators as separate names without risking a "redefinition" error from
// parsing the same statement twice under two different lookups.
typedef struct ComptimeDecl {
    Token      *start; // first token of the declaration
    Token      *last;  // the terminating ';', or a definition's body '{'
    File       *file;
    const char *filename;
    int         input; // input stream the declaration is in
    bool        has_top_level_eq;
    bool initializer_self_contained; // meaningful only if has_top_level_eq
    // true when this range is a function *definition*'s signature
    // `last` is the body's '{' (not a ';', there isn't one), left out so a
    // definition never has its body copied into the spliced-in program.
    // materialize_comptime_range appends a synthetic ';' in this case, since
    // cc_parse_splice_range expects an ordinary terminated declaration.
    bool              synth_semi;
    ComptimeDeclState state;
    // for a function *definition* only, the '}' that closes its body
    // (NULL for every other declaration kind). The
    // ordinary resolver paths above splice the signature only (`last` /
    // `synth_semi`); this range is used by splice_missing_macro_fn_bodies()
    // to pull the whole body into the comptime program when comptime code
    // actually calls the function. `body_spliced` / `body_failed` track
    // that second, independent splice -- `state` above is about the
    // signature splice and may already be CD_DONE when the body sweep runs.
    Token *def_last;
    bool   body_spliced;
    bool   body_failed;
    // The body holds a syntax macro use that the expansion walk has not
    // reached yet, so def_last is unset until it has (cc_comptime_index_body).
    bool body_pending;
    // Typed in a REPL session, all of which counts as the primary file.
    bool from_session;
    struct ComptimeDecl *next_retry;
} ComptimeDecl;

// A place that refers to a pending function: it holds the trap stub's address
// until the body is linked.
typedef struct PendingSite {
    enum { PS_CALL, PS_ADDR, PS_DATA } kind;
    long long loc;    // text index (PS_CALL, PS_ADDR) or data offset (PS_DATA)
    long long addend; // PS_DATA only
} PendingSite;

typedef struct ComptimePending {
    struct ComptimePending *next;
    const char             *name;
    ComptimeDecl           *decl;
    Obj                    *stub; // traps, naming the function
    PendingSite            *sites;
    int                     nsites, cap;
} ComptimePending;

// One name -> declaration registration, chained on hashmap-key collision.
// Collisions cover both a genuine same-name conflict (two different input
// files each declaring `static int counter;`) and ordinary chaining.
typedef struct ComptimeDeclName {
    struct ComptimeDeclName *next;
    ComptimeDecl            *decl;
    ComptimeDeclKind         kind;
} ComptimeDeclName;

static void register_comptime_decl_name(VirtualMachine *vm, HashMap *map,
                                        Token *name_tok, ComptimeDecl *decl,
                                        ComptimeDeclKind kind) {
    if (!name_tok || name_tok->kind != TK_IDENT)
        return;
    ComptimeDeclName *reg =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ComptimeDeclName));
    reg->decl = decl;
    reg->kind = kind;
    reg->next = hashmap_get2(map, name_tok->loc, name_tok->len);
    hashmap_put2(map, name_tok->loc, name_tok->len, reg);
}

// Register each enumerator inside an enum body [brace, semi), where `brace`
// is the enum's own opening '{'. An enumerator is any identifier at
// brace-depth 1 immediately preceded by '{' or ','.
static void index_enum_constants(VirtualMachine *vm, HashMap *ordinary_map,
                                 Token *brace, Token *semi,
                                 ComptimeDecl *decl) {
    int    depth    = 0;
    Token *prev_sig = NULL;
    for (Token *t = brace; t && t != semi; t = t->next) {
        if (equal(t, "{")) {
            depth++;
        } else if (equal(t, "}")) {
            depth--;
            if (depth == 0)
                return;
        } else if (depth == 1 && t->kind == TK_IDENT && prev_sig &&
                   (equal(prev_sig, "{") || equal(prev_sig, ","))) {
            register_comptime_decl_name(vm, ordinary_map, t, decl,
                                        CDK_ENUM_CONST);
        }
        prev_sig = t;
    }
}

// The `{` opening an enum body whose specifier continues at `after`: `{`
// itself, or the one after a C23 `: underlying-type`. NULL for a declaration
// without a body.
static Token *enum_body_brace(Token *after, Token *semi) {
    if (equal(after, ":"))
        while (after != semi && !equal(after, "{"))
            after = after->next;
    return equal(after, "{") ? after : NULL;
}

// Token immediately before the first top-level (depth-0, outside any brace
// body) '[' array-dimension group in [seg_start, seg_last], or seg_last
// itself if there is none -- the candidate declared name for a simple
// (non-function) declarator, with any trailing array dimensions skipped.
// Tokens are singly-linked, so this is a forward scan that remembers the
// position rather than a true backward walk.
//
// Two things a naive '['/']' depth counter gets wrong, both fixed here
//:
//
//  - An array member inside an anonymous struct/union body declared in the
//    same statement as its own declarator (e.g. "typedef struct { char
//    n[32]; } A;") is *inside* the segment, since there is no depth-0 tag
//    pair to end the tag scan early. Without brace tracking, that member's
//    '[' is mistaken for A's own array dimension and the declaration gets
//    indexed under the member's name ("n") instead of "A" -- silently
//    misindexed, surfacing later as an unrelated "expected ','" when
//    something tries to splice "A" and finds no index entry.
//  - A leading C23 attribute-specifier-seq ("[[deprecated]] int dx;") is a
//    double '[' at the very start of the segment, before any real
//    declarator token. Without skipping it as a unit, its first '[' is
//    taken as an array-dimension start with no preceding token, so `result`
//    becomes NULL and the declaration is never indexed at all.
static Token *segment_declarator_name(Token *seg_start, Token *seg_last) {
    Token *result        = seg_last;
    bool   found_bracket = false;
    int    depth         = 0;
    int    brace_depth   = 0;
    Token *prev          = NULL;
    for (Token *t = seg_start; t;) {
        // Skip a C23 attribute-specifier-seq in its entirety -- its
        // brackets are never array dimensions and must not perturb the
        // depth counter below.
        if (brace_depth == 0 && equal(t, "[") && t->next &&
            equal(t->next, "[")) {
            int    attr_depth = 0;
            Token *u          = t;
            for (;;) {
                if (equal(u, "["))
                    attr_depth++;
                else if (equal(u, "]"))
                    attr_depth--;
                bool at_end = (u == seg_last);
                if (attr_depth == 0 || at_end) {
                    prev = u;
                    t    = at_end ? NULL : u->next;
                    break;
                }
                u = u->next;
            }
            continue;
        }
        if (brace_depth == 0 && equal(t, "[")) {
            if (depth == 0 && !found_bracket) {
                result        = prev;
                found_bracket = true;
            }
            depth++;
        } else if (equal(t, "]") && depth > 0) {
            depth--;
        } else if (equal(t, "{")) {
            brace_depth++;
        } else if (equal(t, "}") && brace_depth > 0) {
            brace_depth--;
        }
        if (t == seg_last)
            break;
        prev = t;
        t    = t->next;
    }
    return result;
}

// Returns the '(' token matching `close` (a ')' token in the same segment),
// scanning forward from `seg_start` with a small paren stack. NULL if
// unmatched or the segment is implausibly deeply nested.
#define CD_PAREN_STACK_MAX 32
static Token *find_matching_open_paren(Token *seg_start, Token *close) {
    Token *stack[CD_PAREN_STACK_MAX];
    int    sp = 0;
    for (Token *t = seg_start; t; t = t->next) {
        if (equal(t, "(")) {
            if (sp >= CD_PAREN_STACK_MAX)
                return NULL;
            stack[sp++] = t;
        } else if (equal(t, ")")) {
            if (sp == 0)
                return NULL;
            Token *open = stack[--sp];
            if (t == close)
                return open;
        }
        if (t == close)
            break;
    }
    return NULL;
}

// The last token of [seg_start, seg_last] before any trailing run of
// attribute groups and asm labels (`x __attribute__((aligned(16)))`), which
// would otherwise hide the declared name. NULL if nothing else is left.
static Token *trim_declarator_suffix(Token *seg_start, Token *seg_last) {
    if (!seg_last)
        return NULL;
    Token *end        = seg_last->next;
    Token *run_start  = NULL;
    Token *before_run = NULL;
    Token *prev       = NULL;
    int    depth      = 0;
    for (Token *t = seg_start; t != end;) {
        if (depth == 0) {
            Token *past = cc_skip_declarator_suffix(t);
            // A leading attribute stays: only a run after a token is a suffix.
            if (past != t && prev) {
                if (!run_start) {
                    run_start  = t;
                    before_run = prev;
                }
                Token *last = t;
                while (last != seg_last && last->next != past)
                    last = last->next;
                prev = last;
                t    = last->next;
                continue;
            }
        }
        if (equal(t, "(") || equal(t, "[") || equal(t, "{"))
            depth++;
        else if (equal(t, ")") || equal(t, "]") || equal(t, "}"))
            depth--;
        run_start = NULL;
        prev      = t;
        t         = t->next;
    }
    return run_start ? before_run : seg_last;
}

// Extract the declared name from one comma-delimited declarator segment
// [seg_start, seg_last]. Handles plain declarators (skipping trailing
// arrays), simple function prototypes ("NAME ( ... )"), and function-pointer
// declarators ("( * NAME ) ( ... )", any number of leading '*'). Returns
// NULL -- register nothing -- for anything less confident than that,
// including multi-level function-pointer nesting. Sets *is_simple_proto
// when the segment is specifically the "NAME ( ... )" shape, so the caller
// can tell a function prototype apart from a function-pointer object/typedef
// declarator (both end in ')', but only the former needs CDK_PROTO instead
// of CDK_OBJECT/CDK_TYPEDEF).
static Token *extract_declarator_name(Token *seg_start, Token *seg_last,
                                      bool *is_simple_proto) {
    *is_simple_proto = false;
    if (equal(seg_last, ")")) {
        Token *open = find_matching_open_paren(seg_start, seg_last);
        if (!open)
            return NULL;
        Token *before_open = NULL;
        for (Token *t = seg_start; t && t != open; t = t->next)
            before_open = t;
        if (before_open && before_open->kind == TK_IDENT) {
            *is_simple_proto = true;
            return before_open;
        }
        if (before_open && equal(before_open, ")")) {
            Token *inner_open =
                find_matching_open_paren(seg_start, before_open);
            if (inner_open) {
                Token *name = NULL;
                for (Token *t = inner_open->next; t && t != before_open;
                     t        = t->next)
                    if (t->kind == TK_IDENT)
                        name = t;
                if (name)
                    return name; // function-pointer-shaped declarator
            }
        }
        return NULL;
    }
    Token *name = segment_declarator_name(seg_start, seg_last);
    return (name && name->kind == TK_IDENT) ? name : NULL;
}

// Whether [from, to) may hold a syntax macro use or a reader call. Such a
// declaration is not C until the expansion pass has run, which indexes it then.
static bool names_syntax_macro(VirtualMachine *vm, Token *from, Token *to) {
    if (!vm->compiler.syntax_regs && !vm->compiler.pragma_regs)
        return false;
    for (Token *t = from; t && t != to && t->kind != TK_EOF; t = t->next) {
        if (t->kind == TK_PRAGMA)
            return true;
        if (t->kind == TK_RAW && tok_lit(t)->name_len)
            return true;
        if (t->kind == TK_IDENT)
            for (SyntaxReg *r = vm->compiler.syntax_regs; r; r = r->next)
                if (!r->reader &&
                    cc_syntax_reg_applies(r, vm->compiler.comptime.cur_input) &&
                    equal(t, r->name))
                    return true;
    }
    return false;
}

// Register one already-delimited file-scope declaration [start, semi]
// (`semi` is the terminating ';') into the comptime declaration index.
// `has_top_level_eq`/`eq_tok` come from cc_comptime_index_build's own
// depth-tracked scan (below), letting initializer rule be applied
// later, per name, at splice time (comptime_index_splice) rather than
// eagerly here. Conservative throughout: any segment whose declared name
// can't be confidently identified is simply not registered, which just
// means it stays invisible to demand-driven resolution.
// `is_definition` is true when `semi` is a function definition's opening
// '{' rather than a terminating ';' -- see ComptimeDecl.synth_semi.
// `expanded` is set by the expansion pass. A declaration is indexed once, by
// whichever of the two scans reaches its `semi` first.
static void index_declaration(VirtualMachine *vm, Token *start, Token *semi,
                              bool has_top_level_eq, Token *eq_tok,
                              bool is_definition, bool expanded) {
    if (!start->filename ||
        (!expanded && names_syntax_macro(vm, start, semi)) ||
        hashmap_get_int(&vm->compiler.comptime.comptime_decl_ends,
                        (long long)(intptr_t)semi))
        return;
    File *file = start->file;
    if (file && file->is_system_header)
        return;

    bool saw_typedef = false;
    for (Token *t = start; t != semi; t = t->next) {
        if (equal(t, "typedef")) {
            saw_typedef = true;
            break;
        }
    }

    ComptimeDecl *decl =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ComptimeDecl));
    hashmap_put_int(&vm->compiler.comptime.comptime_decl_ends,
                    (long long)(intptr_t)semi, decl);
    decl->start            = start;
    decl->last             = semi;
    decl->file             = file;
    decl->filename         = start->filename;
    decl->input            = vm->compiler.comptime.cur_input;
    decl->has_top_level_eq = has_top_level_eq;
    decl->initializer_self_contained =
        has_top_level_eq && eq_tok &&
        initializer_is_self_contained(eq_tok, semi);
    decl->synth_semi   = is_definition;
    decl->state        = CD_NEW;
    decl->from_session = cc_tooling(vm)->indexing_session;
    // record the full definition range (through the closing '}') so a
    // later call from comptime code can pull the whole body in, not just the
    // signature. `semi` is the body's opening '{' when is_definition.
    decl->def_last = NULL;
    if (is_definition && !expanded) {
        Token *close = find_matching_brace(semi);
        if (close && !names_syntax_macro(vm, semi, close->next))
            decl->def_last = close;
        else if (close)
            decl->body_pending = true;
    }

    // --- tag: only the first "struct|union|enum IDENT" pair AT DEPTH 0 is
    // inspected. A pair inside a function declarator's parameter list (e.g.
    // "typedef int (*fp)(struct S *);", or a plain prototype
    // "int f(struct S *);") is nested inside '(' ... ')' and is not this
    // declaration's own tag -- it must be skipped, not treated as the tag
    // and used to (wrongly) seed decl_list_start. Depth tracking also
    // correctly ignores a tag pair inside an initializer's "sizeof(struct
    // X)" and, via brace_depth, a nested tag inside an anonymous member
    // (e.g. "struct { struct T *p; } v;" no longer misregisters T as this
    // statement's tag). Mirrors the depth-tracked declarator-list split
    // loop just below.
    Token *decl_list_start = start;
    {
        int paren_depth = 0, bracket_depth = 0, brace_depth = 0;
        for (Token *t = start; t != semi; t = t->next) {
            if (paren_depth == 0 && bracket_depth == 0 && brace_depth == 0 &&
                (equal(t, "struct") || equal(t, "union") || equal(t, "enum")) &&
                t->next && t->next->kind == TK_IDENT) {
                Token *tagname = t->next;
                Token *after   = tagname->next;
                bool   is_enum = equal(t, "enum");
                Token *brace   = is_enum ? enum_body_brace(after, semi)
                                         : (equal(after, "{") ? after : NULL);
                if (after == semi || brace || equal(after, "*") ||
                    equal(after, ",") || (is_enum && equal(after, ":"))) {
                    register_comptime_decl_name(
                        vm, &vm->compiler.comptime.comptime_tag_index, tagname, decl,
                        CDK_TAG);
                    decl_list_start = brace ? brace : after;
                    if (brace) {
                        if (is_enum)
                            index_enum_constants(
                                vm, &vm->compiler.comptime.comptime_decl_index, brace,
                                semi, decl);
                        Token *close    = find_matching_brace(brace);
                        decl_list_start = close ? close->next : brace;
                    } else if (equal(after, ":")) {
                        decl_list_start = semi; // `enum E : int;`
                    }
                }
                break;
            }
            // `enum { A, B }` and `enum : T { A, B }` have no tag to register.
            if (paren_depth == 0 && bracket_depth == 0 && brace_depth == 0 &&
                equal(t, "enum") && t->next && !(t->next->kind == TK_IDENT)) {
                Token *brace = enum_body_brace(t->next, semi);
                if (brace)
                    index_enum_constants(vm, &vm->compiler.comptime.comptime_decl_index,
                                         brace, semi, decl);
            }
            if (equal(t, "("))
                paren_depth++;
            else if (equal(t, ")") && paren_depth > 0)
                paren_depth--;
            else if (equal(t, "["))
                bracket_depth++;
            else if (equal(t, "]") && bracket_depth > 0)
                bracket_depth--;
            else if (equal(t, "{"))
                brace_depth++;
            else if (equal(t, "}") && brace_depth > 0)
                brace_depth--;
        }
    }

    if (decl_list_start == semi)
        return; // tag-only: "struct Foo;" or "struct Foo { ... };"

    // --- declarator list: split on top-level (depth-0) commas ---
    int    paren_depth = 0, bracket_depth = 0, brace_depth = 0;
    Token *seg_start = decl_list_start;
    for (Token *t = decl_list_start;; t = t->next) {
        bool at_boundary =
            (t == semi) || (paren_depth == 0 && bracket_depth == 0 &&
                            brace_depth == 0 && equal(t, ","));
        if (at_boundary) {
            Token *seg_last = NULL;
            for (Token *u = seg_start; u != t; u = u->next)
                seg_last = u;
            // Truncate at this segment's own top-level '=', if any: an
            // initializer's tokens (e.g. the "plain_var" in
            // "int *p = &plain_var") must never be mistaken for the
            // declared name.
            if (seg_last) {
                int eq_depth = 0;
                for (Token *u = seg_start;; u = u->next) {
                    if (equal(u, "(") || equal(u, "[") || equal(u, "{"))
                        eq_depth++;
                    else if (equal(u, ")") || equal(u, "]") || equal(u, "}"))
                        eq_depth--;
                    else if (eq_depth == 0 && equal(u, "=")) {
                        Token *before_eq = NULL;
                        for (Token *v = seg_start; v != u; v = v->next)
                            before_eq = v;
                        seg_last = before_eq;
                        break;
                    }
                    if (u == seg_last)
                        break;
                }
            }
            seg_last = trim_declarator_suffix(seg_start, seg_last);
            if (seg_last) {
                bool   is_simple_proto = false;
                Token *name = extract_declarator_name(seg_start, seg_last,
                                                      &is_simple_proto);
                if (name) {
                    ComptimeDeclKind kind =
                        saw_typedef
                            ? CDK_TYPEDEF
                            : (is_simple_proto ? CDK_PROTO : CDK_OBJECT);
                    register_comptime_decl_name(
                        vm, &vm->compiler.comptime.comptime_decl_index, name, decl,
                        kind);
                }
            }
            if (t == semi)
                break;
            seg_start = t->next;
            continue;
        }
        if (equal(t, "("))
            paren_depth++;
        else if (equal(t, ")") && paren_depth > 0)
            paren_depth--;
        else if (equal(t, "["))
            bracket_depth++;
        else if (equal(t, "]") && bracket_depth > 0)
            bracket_depth--;
        else if (equal(t, "{"))
            brace_depth++;
        else if (equal(t, "}") && brace_depth > 0)
            brace_depth--;
    }
}

// Build the comptime declaration index over all input streams. Idempotent
// per compile (has_comptime_decl_index guards re-entry). The
// declaration-boundary scan (file-scope call skip, function-body skip via
// brace matching, depth-tracked '='/';' detection) records an index entry
// at each terminator via index_declaration, above.
static void index_input(VirtualMachine *vm, Token *tok) {
        while (tok && tok->kind != TK_EOF) {
            Token *start = tok;

            if (starts_file_scope_call(tok)) {
                while (tok && tok->kind != TK_EOF && !equal(tok, ";"))
                    tok = tok->next;
                if (tok && equal(tok, ";"))
                    tok = tok->next;
                continue;
            }

            bool   has_top_level_eq = false;
            bool   is_function_body = false;
            Token *eq_tok           = NULL;
            int    paren_depth      = 0;
            int    bracket_depth    = 0;
            int    brace_depth      = 0;
            Token *prev_sig         = NULL;

            while (tok && tok->kind != TK_EOF) {
                if (brace_depth == 0 && paren_depth == 0 &&
                    bracket_depth == 0) {
                    if (equal(tok, "=")) {
                        has_top_level_eq = true;
                        if (!eq_tok)
                            eq_tok = tok;
                    }

                    // An attribute group may stand between the ')' and '{'.
                    if (equal(tok, "[") && equal(tok->next, "[")) {
                        for (int open = 0; tok->kind != TK_EOF;
                             tok      = tok->next) {
                            open += equal(tok, "[") - equal(tok, "]");
                            if (!open)
                                break;
                        }
                        tok = tok->next;
                        continue;
                    }

                    if (equal(tok, "{") && prev_sig && equal(prev_sig, ")")) {
                        is_function_body = true;
                        // a function *definition*'s signature was
                        // previously invisible to the index -- only a
                        // separately written prototype ("void f(void);")
                        // registered as CDK_PROTO, so a Quote()d/reflected
                        // call to a function that is only ever defined (no
                        // forward declaration) couldn't resolve. Index the
                        // signature here, same as an ordinary prototype
                        // would be, using this '{' as the (non-';') range
                        // terminator. Guarded on !has_top_level_eq to
                        // exclude the one other shape that reaches here with
                        // prev_sig == ")": a file-scope compound-literal
                        // initializer ("struct S s = (struct S){1};"),
                        // which is not a function definition at all.
                        if (!has_top_level_eq)
                            index_declaration(vm, start, tok, false, NULL, true,
                                              false);
                        Token *close = find_matching_brace(tok);
                        tok          = close ? close->next : tok->next;
                        break;
                    }

                    if (equal(tok, ";")) {
                        index_declaration(vm, start, tok, has_top_level_eq,
                                          eq_tok, false, false);
                        tok = tok->next;
                        break;
                    }
                }

                if (equal(tok, "("))
                    paren_depth++;
                else if (equal(tok, ")") && paren_depth > 0)
                    paren_depth--;
                else if (equal(tok, "["))
                    bracket_depth++;
                else if (equal(tok, "]") && bracket_depth > 0)
                    bracket_depth--;
                else if (equal(tok, "{"))
                    brace_depth++;
                else if (equal(tok, "}") && brace_depth > 0)
                    brace_depth--;

                if (!equal(tok, ";"))
                    prev_sig = tok;
                tok = tok->next;
            }

            if (!tok || tok->kind == TK_EOF)
                break;
            if (is_function_body)
                continue;
        }
}

static void cc_comptime_index_build(VirtualMachine *vm, Token **input_tokens,
                                    int count) {
    if (cc_tooling(vm)->has_comptime_decl_index)
        return;
    cc_tooling(vm)->has_comptime_decl_index = true;

    for (int fi = 0; fi < count; fi++) {
        vm->compiler.comptime.cur_input = fi;
        index_input(vm, input_tokens[fi]);
    }
}

void cc_comptime_index_decl(VirtualMachine *vm, Token *start, Token *last,
                            Token *eq_tok, bool is_definition) {
    if (!starts_file_scope_call(start))
        index_declaration(vm, start, last, eq_tok != NULL, eq_tok,
                          is_definition, true);
}

static void link_pending_body(VirtualMachine *vm, ComptimePending *pd);

// The body opened at `brace` is expanded, so comptime code may call it. The
// comptime program may already call it (it was compiled at an earlier use), so
// the body is linked into the program now.
void cc_comptime_index_body(VirtualMachine *vm, Token *brace, Token *close) {
    ComptimeDecl *decl = hashmap_get_int(&vm->compiler.comptime.comptime_decl_ends,
                                         (long long)(intptr_t)brace);
    if (!decl || decl->def_last)
        return;
    decl->def_last = close;
    // A session's rebuild indexed the same tokens into an index of its own.
    for (ComptimePending *p = cc_tooling(vm)->comptime_pending; p; p = p->next)
        if (p->decl == decl || p->decl->last == brace) {
            p->decl = decl;
            link_pending_body(vm, p);
            break;
        }
}

// Copy [start, end) (taken from a ComptimeDecl) into a fresh,
// EOF-terminated token list via copy_macro_token, so the runtime stream
// itself is never mutated or re-linked by the reentrant parse. `synth_semi`
// (ComptimeDecl.synth_semi) appends a synthetic ';' before the EOF
// `end` there is a function definition's '{', so the copied range is just
// the bare signature and needs its own terminator for
// cc_parse_splice_range (parse_decl.c) to see an ordinary declaration.
static Token *materialize_comptime_range(VirtualMachine *vm, Token *start,
                                         Token *end, bool synth_semi) {
    Token  head = {};
    Token *cur  = &head;
    for (Token *t = start; t && t != end && t->kind != TK_EOF; t = t->next)
        cur = cur->next = copy_macro_token(vm, t);
    Token *last = cur != &head ? cur : start;
    if (synth_semi)
        cur = cur->next = new_macro_punct(vm, (char *)";", last);
    cur->next = new_macro_eof(vm, last);
    return head.next;
}

// Shared lookup+splice path behind cc_comptime_resolve_typename/_tag/_var
// (token-based, for the parser's own miss hooks) and
// cc_comptime_resolve_type_name/_value_name (plain-string, for reflection.c
// API entry points like GetType()/VarRef() that look a name up at comptime
// *execution* time rather than during the comptime *parse* -- there is no
// token to intercept there, so those go through this same path by name
// instead). `map` is the appropriate namespace (comptime_decl_index for
// typedefs/objects/functions/enum constants, comptime_tag_index for
// struct/union/enum tags); `kind_mask` restricts which registration(s)
// under the name are eligible -- e.g. a typename lookup only wants a
// CDK_TYPEDEF registration, never an object of the same name that happens
// to share the ordinary-namespace map.
//
// Prefers a registration whose declaration is in the primary file when
// several files register the same name under the requested kind (the
// multi-input-file duplicate-name case); otherwise takes the first
// matching-kind registration.
static bool decl_is_primary(VirtualMachine *vm, const ComptimeDecl *decl) {
    return decl->from_session || in_primary_file(vm, decl->file);
}

static bool has_internal_linkage(const ComptimeDecl *decl) {
    for (Token *t = decl->start; t && t != decl->last && !equal(t, "=");
         t        = t->next)
        if (equal(t, "static") || equal(t, "constexpr"))
            return true;
    return false;
}

bool cc_comptime_names_internal_object(VirtualMachine *vm, const char *name) {
    for (ComptimeDeclName *r = hashmap_get2(&vm->compiler.comptime.comptime_decl_index,
                                            name, (int)strlen(name));
         r; r = r->next)
        if (r->kind == CDK_OBJECT && has_internal_linkage(r->decl))
            return true;
    return false;
}

// Turns the objects declared since `stop` into declarations the runtime parse
// defines: the linker ties an extern one to its definition, and the definition
// of an internal one takes over the Obj. A bodyless static function an
// initializer named is dropped, so a relocation finds the real definition.
static void demote_to_forward(VirtualMachine *vm, Obj *stop) {
    for (Obj **p = &vm->compiler.globals; *p && *p != stop;) {
        Obj *o = *p;
        if (o->is_function && o->is_static && !obj_fn(o)->body) {
            *p = o->next;
            continue;
        }
        if (!o->is_function) {
            // An initializer's literals belong to the runtime definition.
            if (o->is_string_literal || o->name[0] == '.') {
                *p = o->next;
                continue;
            }
            o->is_definition = false;
            o->is_tentative  = false;
            // A reload has no link step to tie an extern one to a new
            // definition, so the parse builds that in the same Obj too.
            if ((o->is_static || cc_tooling(vm)->reload_file_scope_calls) &&
                !o->is_runtime_forward) {
                o->is_runtime_forward = true;
                vm->compiler.runtime_forwards++;
            }
            // Constant expressions read a constexpr's value.
            if (!o->is_constexpr) {
                if (o->init_data) {
                    o->init_data = NULL;
                    obj_set_rel(vm, o, NULL);
                }
                if (obj_init(o)->init_expr)
                    obj_init_mut(vm, o)->init_expr = NULL;
            }
        }
        p = &o->next;
    }
}

static bool splice_decl(VirtualMachine *vm, ComptimeDecl *decl, bool own,
                        bool runtime_object);
static bool splice_with_retries(VirtualMachine *vm, ComptimeDecl *decl,
                                bool own);

static bool comptime_index_splice(VirtualMachine *vm, HashMap *map,
                                  const char *loc, int len,
                                  unsigned kind_mask) {
    // Note: NOT gated on vm->compiler.comptime.in_macro_mode here -- reflection.c's
    // callers (cc_comptime_resolve_type_name/_value_name) run at comptime
    // *execution* time, after compile_macro_program has already returned
    // and reset in_macro_mode to false. The CDK_OBJECT branch below applies
    // its own, narrower in_macro_mode requirement for the one kind where
    // that distinction is load-bearing.
    if (!cc_tooling(vm)->has_comptime_decl_index)
        return false;

    ComptimeDeclName *chain = hashmap_get2(map, loc, len);
    if (!chain)
        return false;

    // A call at file scope declares what it names from its own input, then a
    // declaration in the primary file wins.
    bool own = vm->compiler.comptime.in_preparse_calls && !vm->compiler.comptime.in_macro_mode;
    ComptimeDeclName *pick   = NULL;
    ComptimeDeclName *prefer = NULL;
    for (ComptimeDeclName *r = chain; r; r = r->next) {
        if (!(kind_mask & (1u << r->kind)))
            continue;
        if (!pick)
            pick = r;
        if (own && r->decl->input == vm->compiler.comptime.cur_input) {
            pick = r;
            break;
        }
        if (!prefer && decl_is_primary(vm, r->decl))
            prefer = r;
    }
    if (prefer && !(own && pick->decl->input == vm->compiler.comptime.cur_input))
        pick = prefer;
    if (!pick)
        return false;

    ComptimeDecl *decl = pick->decl;
    // CD_IN_PROGRESS: a cycle (mutually recursive tags/typedefs) -- the
    // declaration currently being spliced references itself, directly or
    // transitively; let the caller's own lookup fail normally (correct for
    // an incomplete-type reference, e.g. a pointer member). CD_RETRY: failed
    // inside the outermost declaration, and is parsed again after it. CD_DONE/
    // CD_FAILED: already resolved (successfully or not) -- never retried.
    // An object named by a file-scope call is declared in the runtime unit,
    // whatever the comptime program already made of it.
    bool runtime_object = pick->kind == CDK_OBJECT && own &&
                          vm->compiler.runtime_file_scope;
    if (decl->state != CD_NEW &&
        !(runtime_object && decl->state != CD_IN_PROGRESS))
        return false;
    if (runtime_object && decl->input != vm->compiler.comptime.cur_input &&
        has_internal_linkage(decl))
        return false;

    // object-splice gate: types, prototypes, and enum constants
    // splice freely once indexed (index-build time already excluded system
    // headers), but a plain OBJECT declarator
    // is real storage -- init_macro_globals zero-fills the macro program's
    // data segment for it, so an ungated splice would let a comptime body
    // silently read back 0 for a global it should never have been able to
    // see, replacing today's loud "undefined variable". Apply the same
    // rule this project has always applied to initialized
    // globals: no initializer -> primary file or a comptime-defining file
    // (comptime_ctx_file_allowed); has an initializer -> primary file only,
    // and only when the initializer is a self-contained constant. Anything
    // else is refused. A refused *initialized* global is recorded for the
    // "declared but not forwarded" diagnostic hint
    // cc_is_dropped_comptime_global, parse.c) -- that hint's wording
    // specifically describes an initializer, so a refused *uninitialized*
    // global (out-of-scope file, rule) is deliberately left off the
    // list and falls through to the ordinary bare "undefined variable"
    // message instead.
    if (pick->kind == CDK_OBJECT && !runtime_object) {
        // Objects additionally require in_macro_mode: compile_macro_program
        // allocates data-segment storage for every global (init_macro_globals,
        // Step 1) exactly once, immediately after the comptime *parse*
        // finishes and before in_macro_mode resets to false. A splice
        // triggered later -- from reflection.c's VarRef()/FindGlobal(),
        // called during comptime *execution* -- would prepend an Obj that
        // never gets a data-segment slot, i.e. a reference to uninitialized
        // storage. There is exactly one compile_macro_program call per
        // compile (macro_fns_compiled guards it), so this is a permanent,
        // not transient, refusal: mark CD_FAILED rather than CD_NEW so nothing
        // retries it. Types, prototypes, and enum constants have no such
        // restriction and splice fine at any point (see below).
        if (!vm->compiler.comptime.in_macro_mode) {
            decl->state = CD_FAILED;
            return false;
        }
        bool allowed = decl->has_top_level_eq
                           ? (decl_is_primary(vm, decl) &&
                              decl->initializer_self_contained)
                           : (decl->from_session ||
                              comptime_ctx_file_allowed(vm, decl->filename));
        if (!allowed) {
            decl->state = CD_FAILED;
            if (decl->has_top_level_eq)
                arena_strarray_push(vm, &vm->compiler.comptime.comptime_dropped_globals,
                                    arena_strndup(vm, loc, len));
            return false;
        }
    }

    return runtime_object ? splice_decl(vm, decl, own, true)
                          : splice_with_retries(vm, decl, own);
}

// In `typedef struct L L; struct L { L *next; };` the body is parsed while the
// typedef that asked for it is in progress, so `L` is unknown and it fails.
static bool splice_with_retries(VirtualMachine *vm, ComptimeDecl *decl,
                                bool own) {
    CcTooling *t = cc_tooling(vm);
    t->splice_depth++;
    if (splice_decl(vm, decl, own, false)) {
        t->splices_done++;
    } else if (t->splice_depth > 1 || t->splice_retries) {
        ComptimeDecl **tail = &t->splice_retries;
        while (*tail)
            tail = &(*tail)->next_retry;
        *tail            = decl;
        decl->next_retry = NULL;
        decl->state      = CD_RETRY;
    }
    // One may need another by value, so go round until none is completed.
    for (int done = -1; t->splice_depth == 1 && t->splice_retries;) {
        ComptimeDecl *list  = t->splice_retries;
        bool          stuck = done == t->splices_done;
        done                = t->splices_done;
        t->splice_retries   = NULL;
        for (ComptimeDecl *d = list, *next; d; d = next) {
            next = d->next_retry;
            if (stuck)
                d->state = CD_FAILED;
            else
                splice_with_retries(vm, d, own);
        }
    }
    t->splice_depth--;
    return decl->state == CD_DONE;
}

static bool splice_decl(VirtualMachine *vm, ComptimeDecl *decl, bool own,
                        bool runtime_object) {
    ComptimeDeclState previous = decl->state;
    decl->state                = CD_IN_PROGRESS;
    // `last->next` is read now: the expansion pass inserts tokens after it.
    Token *end = decl->synth_semi ? decl->last : decl->last->next;
    Token *materialized =
        materialize_comptime_range(vm, decl->start, end, decl->synth_semi);

    // this splice is speculative -- it fires from a lookup miss, and
    // that lookup may be discarded whether or not it resolves (e.g. declspec's
    // continuation probe on a declarator name). cc_parse_splice_range is not
    // transactional: a failed parse leaves the errors it recorded, which
    // aborts the whole comptime compile (compile_macro_program's
    // vm->error_count > saved check), and can leave a half-parsed Obj on
    // vm->compiler.globals that init_macro_globals / Step-2 gen_function would
    // then walk (the hazard). Snapshot both and rewind them on failure,
    // mirroring splice_missing_macro_fn_bodies. The residual partial scope
    // registration the caller already tolerates via CD_FAILED stays tolerated.
    Obj          *globals_before = vm->compiler.globals;
    int           pre_err_count  = vm->error_count;
    CompileError *pre_err_tail   = vm->errors_tail;

    // A runtime declaration must not merge with the comptime program's.
    HashMap decl_map = vm->compiler.global_decl_map;
    if (runtime_object)
        vm->compiler.global_decl_map = (HashMap){0};

    bool          was_splicing   = vm->compiler.comptime.in_index_splice;
    vm->compiler.comptime.in_index_splice = true;
    bool ok                      = cc_parse_splice_range(vm, materialized);
    vm->compiler.comptime.in_index_splice = was_splicing;
    decl->state                  = ok ? CD_DONE : CD_FAILED;
    if (runtime_object) {
        hashmap_deinit(&vm->compiler.global_decl_map);
        vm->compiler.global_decl_map = decl_map;
        decl->state                  = previous;
        if (ok)
            demote_to_forward(vm, globals_before);
    } else if (ok && own && vm->compiler.runtime_file_scope) {
        for (Obj *o = vm->compiler.globals; o != globals_before; o = o->next)
            o->is_input_splice = true;
    }
    if (!ok) {
        // The parse of the input declares the function again and reports the
        // error; it must not merge with the dropped one.
        Scope *file = vm->compiler.runtime_file_scope;
        for (Obj *o = vm->compiler.globals;
             own && file && o != globals_before; o = o->next) {
            if (hashmap_get(&vm->compiler.global_decl_map, o->name) == o)
                hashmap_delete(&vm->compiler.global_decl_map, o->name);
            VarScope *entry = hashmap_get(&file->var_map, o->name);
            if (entry && entry->var == o)
                hashmap_delete_borrowed(&file->var_map, o->name);
        }
        vm->compiler.globals = globals_before;
        if (pre_err_tail)
            pre_err_tail->next = NULL;
        else
            vm->errors = NULL;
        vm->errors_tail = pre_err_tail;
        vm->error_count = pre_err_count;
    }
    return ok;
}

static bool comptime_resolve_tag(VirtualMachine *vm, Token *name_tok) {
    return comptime_index_splice(vm, &vm->compiler.comptime.comptime_tag_index,
                                 name_tok->loc, name_tok->len, 1u << CDK_TAG);
}

static bool comptime_resolve_var(VirtualMachine *vm, Token *name_tok) {
    return comptime_index_splice(
        vm, &vm->compiler.comptime.comptime_decl_index, name_tok->loc, name_tok->len,
        (1u << CDK_OBJECT) | (1u << CDK_PROTO) | (1u << CDK_ENUM_CONST));
}

static bool comptime_resolve_typename(VirtualMachine *vm, Token *name_tok) {
    return comptime_index_splice(vm, &vm->compiler.comptime.comptime_decl_index,
                                 name_tok->loc, name_tok->len,
                                 1u << CDK_TYPEDEF);
}

// plain-string variants of the resolvers above, for reflection.c API
// entry points (GetType(), VarRef(), ...) that a comptime program calls at
// bytecode-execution time with a name string rather than a source token --
// there is no identifier token to intercept on a miss there, so
// __builtin_ast_find_type/__builtin_ast_var_ref call these directly by name
// instead of going through is_typename/find_tag/primary()'s hooks.
// GetType("Name") in particular needs BOTH namespaces tried: it resolves a
// struct/union/enum tag or a typedef through the same call, matching how
// __builtin_ast_find_type's own scope walk checks sc->tags and sc->vars'
// type_def entries together.
bool cc_comptime_resolve_type_name(VirtualMachine *vm, const char *name,
                                   int len) {
    if (!name || len <= 0)
        return false;
    if (comptime_index_splice(vm, &vm->compiler.comptime.comptime_tag_index, name, len,
                              1u << CDK_TAG))
        return true;
    return comptime_index_splice(vm, &vm->compiler.comptime.comptime_decl_index, name,
                                 len, 1u << CDK_TYPEDEF);
}

bool cc_comptime_resolve_value_name(VirtualMachine *vm, const char *name,
                                    int len) {
    if (!name || len <= 0)
        return false;
    return comptime_index_splice(
        vm, &vm->compiler.comptime.comptime_decl_index, name, len,
        (1u << CDK_OBJECT) | (1u << CDK_PROTO) | (1u << CDK_ENUM_CONST));
}

// Find the first top-level '=' in a token list (brace-depth 0).
// Returns the token AT '=', or NULL if none found.
// The declaration as expanded, once the comptime program has been.
static Token *var_tokens(const ComptimeVar *cv) {
    return cv->expanded ? cv->expanded : cv->decl_tokens;
}

static Token *find_top_level_eq(Token *tokens) {
    int depth = 0;
    for (Token *t = tokens; t && t->kind != TK_EOF; t = t->next) {
        if (equal(t, "{"))
            depth++;
        else if (equal(t, "}"))
            depth--;
        else if (depth == 0 && equal(t, "="))
            return t;
    }
    return NULL;
}

typedef enum {
    COMPTIME_AGG_CAST_NONE,
    COMPTIME_AGG_CAST_TAGGED,
    COMPTIME_AGG_CAST_TYPEDEF,
    COMPTIME_AGG_CAST_TYPEOF,
} ComptimeAggregateCastKind;

typedef struct {
    ComptimeAggregateCastKind kind;
    Token                    *kw;   // "struct" or "union" for tagged aggregates
    Token                    *name; // tag or typedef name
} ComptimeAggregateCast;

static bool token_matches_name(Token *tok, const char *name) {
    return tok && tok->kind == TK_IDENT && strlen(name) == (size_t)tok->len &&
           strncmp(tok->loc, name, tok->len) == 0;
}

// Determine which compound-literal cast can initialize a comptime aggregate.
// Handles:
//   - tagged:    struct Dims { ... } dims -> (struct Dims){ ... }
//   - typedef'd: Dims dims                 -> (Dims){ ... }
//   - anonymous: struct { ... } dims       -> (typeof(dims)){ ... }
static ComptimeAggregateCast comptime_aggregate_cast(ComptimeVar *cv) {
    ComptimeAggregateCast cast         = {COMPTIME_AGG_CAST_NONE, NULL, NULL};
    Token                *typedef_name = NULL;
    int                   brace_depth = 0, bracket_depth = 0, paren_depth = 0;

    for (Token *t = cv->decl_tokens; t && t->kind != TK_EOF; t = t->next) {
        if (equal(t, "{"))
            brace_depth++;
        else if (equal(t, "}"))
            brace_depth--;
        else if (equal(t, "["))
            bracket_depth++;
        else if (equal(t, "]"))
            bracket_depth--;
        else if (equal(t, "("))
            paren_depth++;
        else if (equal(t, ")"))
            paren_depth--;

        if (brace_depth != 0 || bracket_depth != 0 || paren_depth != 0)
            continue;
        if (equal(t, "=") || equal(t, ";"))
            break;

        if (equal(t, "struct") || equal(t, "union")) {
            Token *next = t->next;
            if (next && next->kind == TK_IDENT) {
                cast.kind = COMPTIME_AGG_CAST_TAGGED;
                cast.kw   = t;
                cast.name = next;
                return cast;
            }
            cast.kind = COMPTIME_AGG_CAST_TYPEOF;
            return cast;
        }

        if (t->kind == TK_IDENT && !token_matches_name(t, cv->name) &&
            !typedef_name)
            typedef_name = t;
    }

    if (typedef_name) {
        cast.kind = COMPTIME_AGG_CAST_TYPEDEF;
        cast.name = typedef_name;
    }
    return cast;
}

// True if this comptime var's initializer should be evaluated via
// __builtin_comptime_init rather than the constant
// init_data path. Both expand_comptime_program and
// build_comptime_init_fn_tokens call this so they agree on which vars are
// routed through the init fn.
//
// Scalar initializers (= <non-brace-expr>): always routed.
// Aggregate initializers (= { ... }): routed iff a compound-literal cast can
// be synthesized from a tag, typedef name, or typeof(var).
static bool comptime_var_uses_init_fn(ComptimeVar *cv) {
    Token *eq = find_top_level_eq(var_tokens(cv));
    if (!eq)
        return false; // No initializer at all.
    if (!eq->next || !equal(eq->next, "{"))
        return true;  // Scalar expression init.
    // Aggregate init: routable only if a cast form can be synthesized.
    return comptime_aggregate_cast(cv).kind != COMPTIME_AGG_CAST_NONE;
}

// Inject decl_tokens up to (not including) eq_tok, then emit ';'.
// Produces a declaration without its initializer, e.g. "int buf_size ;"
static Token *append_decl_stripped(VirtualMachine *vm, Token *cur,
                                   Token *decl_tokens, Token *eq_tok) {
    bool first = true;
    for (Token *t = decl_tokens; t && t->kind != TK_EOF && t != eq_tok;
         t        = t->next) {
        cur = cur->next =
            first ? copy_macro_token_bol(vm, t) : copy_macro_token(vm, t);
        first = false;
    }
    cur = cur->next = new_macro_punct(vm, ";", eq_tok);
    return cur;
}

// The lvalue the initializer stores through: a `const` variable is still
// initialized, though comptime code cannot assign to it.
#define INIT_LVALUE "*(typeof_unqual(%s)*)&%s="

static Token *append_source(VirtualMachine *vm, Token *cur, const char *text) {
    Token *tok = tokenize_string(vm, "<comptime-init-fn>",
                                 arena_format(vm, "%s", text));
    convert_pp_tokens(vm, tok);
    for (; tok && tok->kind != TK_EOF; tok = tok->next)
        cur = cur->next = tok;
    return cur;
}

// Appends a __builtin_comptime_init function that assigns each comptime var's
// initializer expression in source order. Handles:
//   - scalar expression inits:  name = expr ;
//   - aggregate inits:          name = (<aggregate type>){ ... } ;
// Nothing is appended when no var is routed through it.
static Token *append_comptime_init_fn(VirtualMachine *vm, Token *cur,
                                      ComptimeVar **vars, int count) {
    bool has_any = false;
    for (int i = 0; i < count && !has_any; i++)
        has_any = comptime_var_uses_init_fn(vars[i]) && !vars[i]->keep_value;
    if (!has_any)
        return cur;

    cur = append_source(vm, cur, "void __builtin_comptime_init(void){\n");
    for (int i = 0; i < count; i++) {
        ComptimeVar *cv = vars[i];
        if (!comptime_var_uses_init_fn(cv) || cv->keep_value)
            continue;

        Token *eq        = find_top_level_eq(var_tokens(cv));
        bool   aggregate = eq->next && equal(eq->next, "{");
        ComptimeAggregateCast cast = {0};
        if (aggregate) {
            cast = comptime_aggregate_cast(cv);
            if (cast.kind == COMPTIME_AGG_CAST_NONE)
                continue;
        }
        cur = append_source(vm, cur,
                            arena_format(vm, INIT_LVALUE, cv->name, cv->name));
        if (cast.kind == COMPTIME_AGG_CAST_TAGGED)
            cur = append_source(vm, cur,
                                arena_format(vm, "(%.*s %.*s)", cast.kw->len,
                                             cast.kw->loc, cast.name->len,
                                             cast.name->loc));
        else if (cast.kind == COMPTIME_AGG_CAST_TYPEDEF)
            cur = append_source(vm, cur,
                                arena_format(vm, "(%.*s)", cast.name->len,
                                             cast.name->loc));
        else if (aggregate)
            cur = append_source(vm, cur,
                                arena_format(vm, "(typeof(%s))", cv->name));

        int depth = 0;
        for (Token *t = eq->next; t && t->kind != TK_EOF; t = t->next) {
            if (equal(t, "{"))
                depth++;
            else if (equal(t, "}"))
                depth--;
            else if (depth == 0 && equal(t, ";"))
                break;
            cur = cur->next = copy_macro_token(vm, t);
            if (aggregate && depth == 0)
                break;
        }
        cur = append_source(vm, cur, ";\n");
    }
    return append_source(vm, cur, "}\n");
}

// Names used as enum constants in reflection.h's TypeKind and NodeKind enums.
// User-code macros with these names (e.g. SQLite's #define TK_FLOAT 154 or
// parser-generator TK_*/NK_* tokens) must be temporarily removed before any
// preprocessing pass that includes reflection.h, otherwise the preprocessor
// expands them inside the enum initializers and produces a parse error.
static const char *reflection_enum_names[] = {
    // TypeKind
    "TK_VOID", "TK_BOOL", "TK_CHAR", "TK_SHORT", "TK_INT", "TK_LONG",
    "TK_FLOAT", "TK_DOUBLE", "TK_LDOUBLE", "TK_ENUM", "TK_PTR", "TK_FUNC",
    "TK_ARRAY", "TK_VLA", "TK_STRUCT", "TK_UNION",
    // NodeKind
    "NK_NULL_EXPR", "NK_ADD", "NK_SUB", "NK_MUL", "NK_DIV", "NK_NEG", "NK_MOD",
    "NK_BITAND", "NK_BITOR", "NK_BITXOR", "NK_SHL", "NK_SHR", "NK_EQ", "NK_NE",
    "NK_LT", "NK_LE", "NK_ASSIGN", "NK_COND", "NK_COMMA", "NK_MEMBER",
    "NK_ADDR", "NK_DEREF", "NK_NOT", "NK_BITNOT", "NK_LOGAND", "NK_LOGOR",
    "NK_RETURN", "NK_IF", "NK_FOR", "NK_DO", "NK_SWITCH", "NK_CASE", "NK_BLOCK",
    "NK_GOTO", "NK_GOTO_EXPR", "NK_LABEL", "NK_LABEL_VAL", "NK_FUNCALL",
    "NK_EXPR_STMT", "NK_STMT_EXPR", "NK_VAR", "NK_VLA_PTR", "NK_NUM", "NK_CAST",
    "NK_MEMZERO", "NK_ASM", "NK_CAS", "NK_EXCH", "NK_FRAME_ADDR",
    "NK_BLOCK_LITERAL", "NK_BLOCK_CALL", "NK_MACRO_CALL", "NK_COMPLEX",
    "NK_UNREACHABLE", "NK_BITOP", "NK_OVERFLOW_ARITH", "NK_INIT_SPLICE",
    "NK_ALOAD", "NK_ASTORE", "NK_RETURN_ADDR", "NK_DYNOBJ_SIZE", "NK_FENCE",
    "NK_VA_NAMED_COUNT", "NK_VECTOR_OP",
    // AstJumpKind, AstBitop, AstOverflowOp
    "AST_JUMP_GOTO", "AST_JUMP_BREAK", "AST_JUMP_CONTINUE", "AST_BITOP_CLZ",
    "AST_BITOP_CTZ", "AST_BITOP_POPCOUNT", "AST_BITOP_PARITY", "AST_BITOP_FFS",
    "AST_BITOP_BSWAP", "AST_OVERFLOW_ADD", "AST_OVERFLOW_SUB",
    "AST_OVERFLOW_MUL", NULL};
#define REFLECTION_ENUM_NAMES_COUNT 93
_Static_assert(sizeof(reflection_enum_names) / sizeof(*reflection_enum_names) ==
                   REFLECTION_ENUM_NAMES_COUNT,
               "REFLECTION_ENUM_NAMES_COUNT must match reflection_enum_names");

// Remove reflection.h enum-constant macros from the live table, storing each
// previous value in saved[] (indexed by position in reflection_enum_names[]).
// Call reflection_enum_names_restore() to put them back.
static void reflection_enum_names_hide(VirtualMachine *vm, void **saved) {
    for (int i = 0; reflection_enum_names[i]; i++) {
        saved[i] =
            hashmap_get(&vm->compiler.macros, (char *)reflection_enum_names[i]);
        if (saved[i])
            hashmap_delete(&vm->compiler.macros,
                           (char *)reflection_enum_names[i]);
    }
}

// A captured declaration's text, without the `#line` that names where it was.
static const char *pending_text(const char *entry) {
    if (strncmp(entry, "#line ", 6))
        return entry;
    const char *nl = strchr(entry, '\n');
    return nl ? nl + 1 : entry;
}

// The inputs share one comptime program, so a declaration two of them expand
// alike counts once, as from a header both include. Each file of a session is
// an input of its own here.
typedef struct SharedDecl {
    uint64_t            hash; // the key
    // Counted, as appending a declaration relinks its last token.
    Token              *first;
    int                 len;
    const ComptimeText *group; // the entry whose input emitted `seen` copies
    int                seen, emitted;
    struct SharedDecl *next;
} SharedDecl;

static bool same_group(const ComptimeText *a, const ComptimeText *b) {
    return a->input == b->input &&
           (a->input != CC_SESSION_INPUT || !strcmp(a->source, b->source));
}

static bool same_regions(const CcRegion *a, const CcRegion *b) {
    for (; a && b; a = a->next, b = b->next)
        if (a->on != b->on || strcmp(a->name, b->name))
            return false;
    return !a && !b;
}

// The same spellings, laid out and checked the same way.
static bool same_decl(Token *a, Token *b, int len) {
    for (int i = 0; i < len; i++, a = a->next, b = b->next) {
        if (a->kind != b->kind || a->len != b->len ||
            memcmp(a->loc, b->loc, (size_t)a->len))
            return false;
        const TokenState *x = tok_state(a), *y = tok_state(b);
        if (x != y && (x->pack_align != y->pack_align ||
                       x->visibility != y->visibility || x->stdc != y->stdc ||
                       !same_regions(x->regions, y->regions)))
            return false;
    }
    return true;
}

// Appends the declarations of `tok`, one entry's expansion, that no earlier
// input already gave. Repeats within one input stay, to be reported.
static Token *append_unshared(VirtualMachine *vm, HashMap *seen, Token *cur,
                              Token *tok, const ComptimeText *entry) {
    while (tok && tok->kind != TK_EOF) {
        Token   *end = cc_decl_end(tok);
        uint64_t h   = 1469598103934665603ULL;
        int      len = 0;
        for (Token *t = tok; t != end; t = t->next, len++) {
            for (int i = 0; i < t->len; i++)
                h = (h ^ (unsigned char)t->loc[i]) * 1099511628211ULL;
            h = (h ^ 0x100) * 1099511628211ULL;
        }
        SharedDecl *head = hashmap_get2(seen, (char *)&h, sizeof h);
        SharedDecl *d    = head;
        while (d && (d->len != len || !same_decl(d->first, tok, len)))
            d = d->next;
        if (!d) {
            d  = arena_alloc(&vm->compiler.parser_arena, sizeof *d);
            *d = (SharedDecl){
                .hash = h, .first = tok, .len = len, .next = head};
            hashmap_put2(seen, (char *)&d->hash, sizeof h, d);
        }
        if (!d->group || !same_group(d->group, entry)) {
            d->group = entry;
            d->seen  = 0;
        }
        bool keep = ++d->seen > d->emitted;
        if (keep)
            d->emitted = d->seen;
        while (tok != end) {
            Token *next = tok->next;
            if (keep)
                cur = cur->next = tok;
            tok = next;
        }
    }
    return cur;
}

// A comptime function or variable as its first copy reads, and the macros
// every copy of it names.
typedef struct {
    ComptimeText entry;
    Token       *tokens; // expanded
    HashMap      uses;
} ComptimeCopy;

typedef struct ComptimeGroup {
    int                   input;   // the session is one, as it has one table
    HashMap               overlay; // the macros only its comptime code defines
    struct ComptimeGroup *next;
} ComptimeGroup;

typedef struct {
    VirtualMachine *vm;
    ComptimeGroup  *groups, *group; // the input the live table is for
    const HashMap  *view;           // the table it was made from
    HashMap         decls, fns, vars;
} Expansion;

// Makes the live macro table the one in force where `e` is written.
// TODO: each input expands the comptime headers again; share an expansion
// between inputs whose macros agree (#442).
static void enter_entry(Expansion *x, const ComptimeText *e) {
    VirtualMachine *vm = x->vm;
    ComptimeGroup  *g  = x->groups;
    while (g && g->input != e->input)
        g = g->next;
    if (!g) {
        g  = arena_alloc(&vm->compiler.parser_arena, sizeof *g);
        *g = (ComptimeGroup){.input = e->input, .next = x->groups};
        x->groups = g;
    }
    if (g != x->group) {
        // Each input reads its own headers.
        hashmap_deinit(&vm->compiler.pragma_once);
        hashmap_deinit(&vm->compiler.include_guards);
        vm->compiler.pragma_once    = (HashMap){};
        vm->compiler.include_guards = (HashMap){};
    } else if (e->macros == x->view) {
        return;
    }
    x->group = g;
    x->view  = e->macros;
    hashmap_restore(&vm->compiler.macros,
                    cc_comptime_macros(e->macros, &g->overlay));
    void *enum_macros[REFLECTION_ENUM_NAMES_COUNT];
    reflection_enum_names_hide(vm, enum_macros);
}

static void expand_text(Expansion *x, Token **cur, const ComptimeText *e) {
    VirtualMachine *vm  = x->vm;
    Token          *tok = tokenize_string(vm, "<comptime-include>",
                                          arena_format(vm, "%s\n", e->text));
    vm->compiler.macro_logging = true;
    tok                        = preprocess(vm, tok);
    vm->compiler.macro_logging = false;
    cc_comptime_macros_record(vm, e->macros, e->outer, &x->group->overlay);
    *cur = append_unshared(vm, &x->decls, *cur, tok, e);
}

// `tokens` expanded, with what they #define their own.
static Token *expand_isolated(VirtualMachine *vm, Token *tokens) {
    Token  head = {};
    Token *cur  = head.next =
        new_macro_scope_marker(vm, TK_MACRO_SCOPE_PUSH, tokens);
    cur         = append_token_list(vm, cur, tokens);
    cur = cur->next = new_macro_scope_marker(vm, TK_MACRO_SCOPE_POP, tokens);
    cur->next       = new_macro_eof(vm, tokens);
    return preprocess(vm, head.next);
}

typedef struct {
    VirtualMachine *vm;
    StringArray     added;
} FillWalk;

static int fill_macro_iter(char *key, int keylen, void *val, void *data) {
    FillWalk *w = data;
    if (!hashmap_get2(&w->vm->compiler.macros, key, keylen)) {
        hashmap_put2(&w->vm->compiler.macros, key, keylen, val);
        strarray_push(&w->added, arena_strndup(w->vm, key, keylen));
    }
    return 0;
}

typedef struct {
    int         input;
    const char *path;
} InputWalk;

static int input_path_iter(char *key, int keylen, void *val, void *data) {
    InputWalk *w = data;
    if ((int)(intptr_t)val - 1 != w->input)
        return 0;
    w->path = key;
    return 1;
}

// The command-line file that queued `e`, or the file itself in a session.
static const char *input_name(VirtualMachine *vm, const ComptimeText *e) {
    InputWalk w = {e->input, e->source};
    if (e->input != CC_SESSION_INPUT)
        hashmap_foreach(&vm->compiler.deps.tu_inputs, input_path_iter, &w);
    const char *slash = strrchr(w.path, '/');
    return slash ? slash + 1 : w.path;
}

// Expands one copy of a function or variable. Copies share one definition, so
// their macros must not disagree; a macro only some define is used.
static Token *expand_copy(Expansion *x, HashMap *copies, const ComptimeText *e,
                          Token *tokens, const char *kind) {
    VirtualMachine *vm = x->vm;
    ComptimeCopy   *c  = hashmap_get(copies, (char *)e->name);
    // A session redefinition replaces what it had.
    if (c && e->input == CC_SESSION_INPUT && c->entry.input == e->input) {
        hashmap_deinit(&c->uses);
        c = NULL;
    }
    bool grew = false;
    if (!c) {
        c  = arena_alloc(&vm->compiler.parser_arena, sizeof *c);
        *c = (ComptimeCopy){.entry = *e};
        hashmap_put(copies, (char *)e->name, c);
        cc_macro_uses(vm, tokens, &c->uses, &grew);
        return c->tokens = expand_isolated(vm, tokens);
    }
    const char *clash = cc_macro_uses(vm, tokens, &c->uses, &grew);
    if (clash)
        error_tok(vm, tokens,
                  "comptime %s '%s' uses macro '%s', defined differently for "
                  "%s and %s",
                  kind, e->name, clash, input_name(vm, &c->entry),
                  input_name(vm, e));
    if (grew) {
        FillWalk w = {.vm = vm};
        hashmap_foreach(&c->uses, fill_macro_iter, &w);
        c->tokens = expand_isolated(vm, tokens);
        for (int i = 0; i < w.added.len; i++)
            hashmap_delete(&vm->compiler.macros, w.added.data[i]);
        free(w.added.data);
    }
    return c->tokens;
}

static int free_uses_iter(char *key, int keylen, void *val, void *data) {
    (void)key;
    (void)keylen;
    (void)data;
    hashmap_deinit(&((ComptimeCopy *)val)->uses);
    return 0;
}

// Appends the comptime program: every queued entry read under the macros where
// it is written, in source order, then declarations, variables, prototypes,
// definitions and the initializer function.
static void append_comptime_program(VirtualMachine *vm, Token *cur,
                                    MacroFn **macros, int count) {
    Expansion x = {.vm = vm};
    // An error may have left the last build's recording behind.
    vm->compiler.macro_logging = false;
    hashmap_deinit(&vm->compiler.macro_log);
    vm->compiler.macro_log = (HashMap){};

    // Reverse comptime_vars to source order (list is prepended, so reversed).
    int nv = 0;
    for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next)
        nv++;
    ComptimeVar **vars = nv > 0 ? alloca(nv * sizeof(ComptimeVar *)) : NULL;
    if (nv > 0) {
        int idx = nv - 1;
        for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next)
            vars[idx--] = cv;
    }

    // Reading a header can queue more, which waits for the next build.
    int           n = vm->compiler.comptime_pending_includes.len;
    ComptimeText *q = arena_alloc(&vm->compiler.parser_arena,
                                  (size_t)(n + 1) * sizeof *q);
    if (n)
        memcpy(q, vm->compiler.comptime_pending_includes.data,
               (size_t)n * sizeof *q);
    for (int i = 0; i < n; i++) {
        ComptimeText *e = &q[i];
        if (e->kind == CC_QUEUED_TEXT) {
            enter_entry(&x, e);
            expand_text(&x, &cur, e);
        } else if (e->kind == CC_QUEUED_FUNCTION) {
            for (int j = 0; j < count; j++)
                if (!strcmp(macros[j]->name, e->name)) {
                    enter_entry(&x, e);
                    expand_copy(&x, &x.fns, e, macros[j]->body_tokens,
                                "function");
                    break;
                }
        } else {
            for (int j = 0; j < nv; j++)
                if (!strcmp(vars[j]->name, e->name)) {
                    enter_entry(&x, e);
                    vars[j]->expanded = expand_copy(
                        &x, &x.vars, e, vars[j]->decl_tokens, "variable");
                    break;
                }
        }
    }

    // Vars routed through __builtin_comptime_init have their initializer
    // stripped so the parser never sees a non-constant expression as a global
    // initializer. The stripped var is declared as a zero-initialized global;
    // __builtin_comptime_init fills it in at VM run time. Uninitialised vars,
    // and aggregate vars whose initializer is constant or whose tag cannot be
    // synthesized, are injected as-is (constant path).
    for (int i = 0; i < nv; i++) {
        ComptimeVar *cv = vars[i];
        if (comptime_var_uses_init_fn(cv))
            cur = append_decl_stripped(vm, cur, var_tokens(cv),
                                       find_top_level_eq(var_tokens(cv)));
        else
            cur = append_token_list(vm, cur, var_tokens(cv));
    }

    Token **defs = arena_alloc(&vm->compiler.parser_arena,
                               (size_t)(count + 1) * sizeof *defs);
    for (int i = 0; i < count; i++) {
        ComptimeCopy *c = hashmap_get(&x.fns, macros[i]->name);
        if (!c)
            error("comptime function '%s' was not queued", macros[i]->name);
        defs[i] = c->tokens;
        cur     = append_macro_prototype(vm, cur, defs[i]);
    }
    for (int i = 0; i < count; i++)
        cur = append_token_list(vm, cur, defs[i]);

    // Runs after bytecode is compiled to evaluate scalar comptime var
    // initializers that call comptime functions.
    cur = append_comptime_init_fn(vm, cur, vars, nv);

    cur->next = new_macro_eof(vm, count > 0 ? macros[count - 1]->body_tokens : NULL);

    for (ComptimeGroup *g = x.groups; g; g = g->next)
        hashmap_deinit(&g->overlay);
    hashmap_foreach(&x.fns, free_uses_iter, NULL);
    hashmap_foreach(&x.vars, free_uses_iter, NULL);
    hashmap_deinit(&x.fns);
    hashmap_deinit(&x.vars);
    hashmap_deinit(&x.decls);
}

static Obj *find_macro_function(Obj *prog, const char *name) {
    for (Obj *obj = prog; obj; obj = obj->next) {
        if (obj->is_function && obj_fn(obj)->body &&
            strlen(obj->name) == strlen(name) &&
            strncmp(obj->name, name, strlen(name)) == 0)
            return obj;
    }
    return NULL;
}

// The functions find_macro_function() finds, by name, for many lookups in a
// program that does not change meanwhile. Free with hashmap_deinit_borrowed().
static HashMap index_macro_functions(Obj *prog) {
    HashMap fns = {0};
    for (Obj *obj = prog; obj; obj = obj->next)
        if (obj->is_function && obj_fn(obj)->body &&
            !hashmap_get(&fns, obj->name))
            hashmap_put_borrowed(&fns, obj->name, obj);
    return fns;
}

static Obj *find_macro_global(Obj *prog, const char *name) {
    size_t len = strlen(name);
    for (Obj *obj = prog; obj; obj = obj->next) {
        if (!obj->is_function && strlen(obj->name) == len &&
            strncmp(obj->name, name, len) == 0)
            return obj;
    }
    return NULL;
}

static Obj *find_macro_obj(Obj *prog, const char *name) {
    size_t len = strlen(name);
    for (Obj *obj = prog; obj; obj = obj->next) {
        if (obj->name && strlen(obj->name) == len &&
            strncmp(obj->name, name, len) == 0)
            return obj;
    }
    return NULL;
}

// A comptime-program global's bytes. A thread-local's are in the comptime
// main thread's copy once a run has made it, else in the template.
static char *macro_global_addr(VirtualMachine *vm, Obj *var) {
    if (!var->is_tls)
        return vm->data_seg + var->offset;
    return ((size_t)var->offset < vm->ct_tls_live_size ? vm->ct_tls_seg
                                                        : vm->ct_tls_template) +
           var->offset;
}

// Read a scalar value from the macro VM's data segment.
// Valid after init_macro_globals has allocated storage; the value may have
// been written by a constant-initializer memcpy, by __builtin_comptime_init, or
// left as zero (no initializer).
static bool read_comptime_scalar(VirtualMachine *vm, Obj *obj,
                                 bool *is_float_out, int64_t *int_out,
                                 double *float_out) {
    if (!obj)
        return false;
    char    *base = macro_global_addr(vm, obj);
    TypeKind kind = obj->ty->kind;
    switch (kind) {
        case TY_FLOAT:
            *is_float_out = true;
            *float_out    = (double)(*(float *)base);
            return true;
        case TY_DOUBLE:
        case TY_LDOUBLE:
            *is_float_out = true;
            *float_out    = *(double *)base;
            return true;
        default:
            if (obj->ty->size == 1) {
                *int_out = obj->ty->is_unsigned ? (int64_t)*(uint8_t *)base
                                                : (int64_t)*(int8_t *)base;
            } else if (obj->ty->size == 2) {
                *int_out = obj->ty->is_unsigned ? (int64_t)*(uint16_t *)base
                                                : (int64_t)*(int16_t *)base;
            } else if (obj->ty->size == 4) {
                *int_out = obj->ty->is_unsigned ? (int64_t)*(uint32_t *)base
                                                : (int64_t)*(int32_t *)base;
            } else {
                *int_out = (int64_t)*(int64_t *)base;
            }
            *is_float_out = false;
            return true;
    }
}

static Obj *make_comptime_shadow_obj(VirtualMachine *vm, Obj *src) {
    if (!vm || !src || !src->ty || src->ty->size <= 0)
        return NULL;

    Obj *dst = arena_alloc(&vm->compiler.parser_arena, sizeof(Obj));
    memset(dst, 0, sizeof(Obj));
    dst->name =
        arena_format(vm, ".L.comptime.%d", vm->compiler.unique_name_counter++);
    dst->display_name       = dst->name;
    dst->ty                 = src->ty;
    dst->align              = src->ty->align;
    dst->tok                = src->tok;
    dst->is_static          = true;
    dst->is_definition      = true;
    dst->is_macro_generated = true;
    dst->init_data = arena_alloc(&vm->compiler.parser_arena, src->ty->size);
    memcpy(dst->init_data, macro_global_addr(vm, src), src->ty->size);
    return dst;
}

// Execute the synthesized __builtin_comptime_init function (if present) to
// evaluate scalar comptime variable initializers that call comptime
// functions. Must be called after gen_function + patch_macro_call_addresses
// so all bytecode and call targets are resolved.
static void run_comptime_var_initializers(VirtualMachine *vm, Obj *macro_prog) {
    Obj *init_fn = find_macro_function(macro_prog, "__builtin_comptime_init");
    if (!init_fn)
        return;

    if (vm->debug_vm)
        printf("Running __builtin_comptime_init for comptime variable "
               "initializers...\n");

    VirtualMachine *saved_current_vm = __builtin_current_vm;
    __builtin_current_vm             = vm;
    bool failed;
    int  eval_rc = cc_run_comptime(vm, (Pc)obj_fn(init_fn)->code_addr, NULL,
                                   NULL, NULL, &failed);
    __builtin_current_vm = saved_current_vm;
    if (failed)
        longjmp(*vm->error_jmp_buf, 1);
    Token *fault_tok = vm->runtime_fault
                           ? cc_comptime_fault_tok(vm, init_fn->tok)
                           : NULL;

    if (eval_rc == CCCC_HOST_SIGNAL_RC) {
        int sig                   = vm->dbg.host_fault_signal;
        vm->dbg.host_fault_signal = 0;
        error_tok(vm, init_fn->tok,
                  "compile-time execution terminated by host signal %d", sig);
    }
    // A plain opcode-handler fault (e.g. RETBUF finding an unallocated pool)
    // is not CCCC_HOST_SIGNAL_RC -- it returns -1 through the normal dispatch
    // path (see cccc_vm_note_fault/VM_TRAP_OR_RETURN, src/core/vm.c). Left
    // unchecked, the comptime var initializer silently aborts mid-run and the
    // build carries on as if nothing happened.
    else if (vm->runtime_fault)
        error_tok(vm, fault_tok,
                  "compile-time execution aborted (opcode '%s' faulted)",
                  vm->runtime_fault_op ? vm->runtime_fault_op : "?");

    if (vm->debug_vm)
        printf("__builtin_comptime_init completed.\n");
}

// For a host among its diagnostics, else to stderr.
static void warn_comptime_var(VirtualMachine *vm, const ComptimeVar *cv,
                              const char *problem) {
    if (vm->embedded)
        warn_tok(vm, cv->decl_tokens, CCCC_WARN_CPP, "comptime var '%s' %s",
                 cv->name, problem);
    else
        fprintf(stderr, "Warning: comptime var '%s' %s\n", cv->name, problem);
}

static void evaluate_comptime_vars(VirtualMachine *vm, Obj *macro_prog) {
    for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next) {
        if (cv->is_evaluated)
            continue;

        Obj *obj = find_macro_global(macro_prog, cv->name);
        if (!obj) {
            warn_comptime_var(vm, cv, "not found in macro program");
            continue;
        }

        // Pointer vars create relocations — rejected at preprocess time, but
        // guard here too in case something slips through.
        if (obj_init(obj)->rel) {
            warn_comptime_var(vm, cv,
                              "has a relocation (pointer/string vars are "
                              "not yet supported)");
            continue;
        }

        TypeKind kind = obj->ty->kind;
        cv->ptr_obj   = make_comptime_shadow_obj(vm, obj);
        if (kind == TY_STRUCT || kind == TY_UNION) {
            // Routed vars: __builtin_comptime_init wrote the bytes
            // into the data segment, so init_data is NULL — that is expected.
            // Non-routed vars (constant path): init_data must be present.
            if (!obj->init_data && !comptime_var_uses_init_fn(cv)) {
                warn_comptime_var(vm, cv,
                                  "is a struct or union with a non-constant "
                                  "initializer that could not be routed "
                                  "through __builtin_comptime_init");
                continue;
            }

            cv->is_struct = true;
            char *base    = macro_global_addr(vm, obj);
            for (Member *mem = type_agg(obj->ty)->members; mem;
                 mem         = mem->next) {
                if (mem->is_bitfield)
                    continue;
                TypeKind mk = mem->ty->kind;
                // Only scalar integer and float members are exposed.
                if (mk == TY_STRUCT || mk == TY_UNION || mk == TY_ARRAY ||
                    mk == TY_PTR)
                    continue;

                ComptimeVarMember *m = arena_alloc(&vm->compiler.parser_arena,
                                                   sizeof(ComptimeVarMember));
                memset(m, 0, sizeof(ComptimeVarMember));
                if (mem->name) {
                    char *mname = arena_alloc(&vm->compiler.parser_arena,
                                              mem->name->len + 1);
                    memcpy(mname, mem->name->loc, mem->name->len);
                    mname[mem->name->len] = '\0';
                    m->name               = mname;
                }

                char *mbase = base + mem->offset;
                if (mk == TY_FLOAT) {
                    m->is_float  = true;
                    m->float_val = (double)(*(float *)mbase);
                } else if (mk == TY_DOUBLE || mk == TY_LDOUBLE) {
                    m->is_float  = true;
                    m->float_val = *(double *)mbase;
                } else {
                    int sz = mem->ty->size;
                    if (sz == 1)
                        m->int_val = mem->ty->is_unsigned
                                         ? (int64_t)*(uint8_t *)mbase
                                         : (int64_t)*(int8_t *)mbase;
                    else if (sz == 2)
                        m->int_val = mem->ty->is_unsigned
                                         ? (int64_t)*(uint16_t *)mbase
                                         : (int64_t)*(int16_t *)mbase;
                    else if (sz == 4)
                        m->int_val = mem->ty->is_unsigned
                                         ? (int64_t)*(uint32_t *)mbase
                                         : (int64_t)*(int32_t *)mbase;
                    else
                        m->int_val = *(int64_t *)mbase;
                }

                m->next     = cv->members;
                cv->members = m;
            }
        } else {
            // Scalar: read from data segment unconditionally. The value is
            // valid after init_macro_globals allocates storage — it was either
            // written by a constant-initializer memcpy (init_data path), by
            // __builtin_comptime_init (non-constant path), or is
            // zero for an uninitialised var.
            read_comptime_scalar(vm, obj, &cv->is_float, &cv->int_val,
                                 &cv->float_val);
        }

        cv->is_evaluated = true;

        if (vm->debug_vm) {
            if (cv->is_struct)
                printf("Evaluated comptime struct '%s'\n", cv->name);
            else if (cv->is_float)
                printf("Evaluated comptime var '%s' = %f\n", cv->name,
                       cv->float_val);
            else
                printf("Evaluated comptime var '%s' = %lld\n", cv->name,
                       cv->int_val);
        }
    }
}

// Data segment storage for one comptime-program global, with its constant
// initializer bytes.
static void alloc_macro_global(VirtualMachine *vm, Obj *var) {
    if (var->is_tls) {
        cc_comptime_tls_alloc(vm, var);
        return;
    }
    long long offset = vm->data_ptr - vm->data_seg;
    offset           = (offset + 7) & ~7;
    vm->data_ptr     = vm->data_seg + offset;
    if (vm_data_ensure(vm, var->ty->size) != 0)
        error("codegen: data segment overflow (limit: %d bytes)",
              vm->poolsize_max);
    var->offset = vm->data_ptr - vm->data_seg;

    if (var->init_data)
        memcpy(vm->data_ptr, var->init_data, var->ty->size);

    vm->data_ptr += var->ty->size;
}

static void init_macro_globals(VirtualMachine *vm, Obj *macro_prog) {
    int num_globals = 0;
    for (Obj *var = macro_prog; var; var = var->next) {
        if (!var->is_function)
            num_globals++;
    }

    if (num_globals == 0)
        return;

    Obj **globals_arr = alloca(num_globals * sizeof(Obj *));
    int   idx         = num_globals - 1;
    for (Obj *var = macro_prog; var; var = var->next) {
        if (!var->is_function)
            globals_arr[idx--] = var;
    }

    for (int i = 0; i < num_globals; i++)
        alloc_macro_global(vm, globals_arr[i]);
}

// Whether `a` and `b` are the same comptime-program storage: a named global,
// or a static of the same function with the same name and layout.
static bool same_macro_storage(Obj *a, Obj *b) {
    if (a->is_function || b->is_function || a->is_tls != b->is_tls || !a->ty ||
        !b->ty || !types_same_layout(a->ty, b->ty))
        return false;
    if (obj_fn(a)->static_owner || obj_fn(b)->static_owner)
        return obj_fn(a)->static_owner && obj_fn(b)->static_owner &&
               !strcmp(obj_fn(a)->static_owner->name, obj_fn(b)->static_owner->name) &&
               a->display_name && b->display_name &&
               !strcmp(a->display_name, b->display_name);
    return a->name && b->name && a->name[0] != '.' && !strcmp(a->name, b->name);
}

static ComptimeVar *find_comptime_var_named(VirtualMachine *vm,
                                            const char     *name) {
    for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next)
        if (!strcmp(cv->name, name))
            return cv;
    return NULL;
}

// Storage for a rebuilt comptime program: what matches a global of `old_prog`
// keeps its offset, and so its value; the rest is allocated and initialized.
// Returns the kept globals through `kept` (arena-allocated) and their count.
static int rebuild_macro_globals(VirtualMachine *vm, Obj *new_prog,
                                 Obj *old_prog, Obj ***kept) {
    int n_old = 0, n_new = 0;
    for (Obj *o = old_prog; o; o = o->next)
        n_old += !o->is_function;
    for (Obj *o = new_prog; o; o = o->next)
        n_new += !o->is_function;
    Obj **old_arr = alloca((size_t)(n_old + 1) * sizeof(Obj *));
    Obj **new_arr = alloca((size_t)(n_new + 1) * sizeof(Obj *));
    bool *used    = alloca((size_t)(n_old + 1) * sizeof(bool));
    int   i       = 0;
    for (Obj *o = old_prog; o; o = o->next)
        if (!o->is_function)
            old_arr[i++] = o;
    i = n_new;
    for (Obj *o = new_prog; o; o = o->next)
        if (!o->is_function)
            new_arr[--i] = o;
    memset(used, 0, (size_t)(n_old + 1) * sizeof(bool));

    *kept       = arena_alloc(&vm->compiler.parser_arena,
                              (size_t)(n_new + 1) * sizeof(Obj *));
    int n_kept  = 0;
    for (i = 0; i < n_new; i++) {
        Obj         *nv = new_arr[i];
        ComptimeVar *cv = nv->name ? find_comptime_var_named(vm, nv->name)
                                   : NULL;
        bool         is_kept = false;
        if (!cv || cv->keep_value)
            for (int j = n_old - 1; j >= 0 && !is_kept; j--)
                if (!used[j] && same_macro_storage(old_arr[j], nv)) {
                    nv->offset    = old_arr[j]->offset;
                    used[j]       = true;
                    is_kept       = true;
                    (*kept)[n_kept++] = nv;
                }
        if (!is_kept)
            alloc_macro_global(vm, nv);
    }
    return n_kept;
}

static ComptimePending *find_pending(VirtualMachine *vm, const char *name) {
    for (ComptimePending *p = cc_tooling(vm)->comptime_pending; p; p = p->next)
        if (!strcmp(p->name, name))
            return p;
    return NULL;
}

// The pending function `name`'s stub, once it has code; NULL if `name` is not
// pending.
static Obj *pending_stub(VirtualMachine *vm, const char *name) {
    ComptimePending *p = find_pending(vm, name);
    return p && p->stub && obj_fn(p->stub)->body ? p->stub : NULL;
}

static void pending_record(VirtualMachine *vm, const char *name, int kind,
                           long long loc, long long addend) {
    ComptimePending *p = find_pending(vm, name);
    if (p->nsites == p->cap) {
        int          cap = p->cap ? p->cap * 2 : 4;
        PendingSite *sites =
            arena_alloc(&vm->compiler.parser_arena, cap * sizeof *sites);
        if (p->nsites)
            memcpy(sites, p->sites, p->nsites * sizeof *sites);
        p->sites = sites;
        p->cap   = cap;
    }
    p->sites[p->nsites++] =
        (PendingSite){.kind = kind, .loc = loc, .addend = addend};
}

// Defined in src/core/codegen_regalloc.c (declared in codegen_internal.h for
// the codegen TU group, which this file is not part of). Used below to bind an
// unresolved comptime CALL / function-address / relocation to an FFI-
// registered host symbol, exactly as the runtime patcher does
// (src/core/codegen_func.c, src/core/codegen_regalloc.c). Not taken from
// internal.h because main.c has its own file-static obj_external_name.
int find_ffi_function(VirtualMachine *vm, const char *name);
int ffi_index_for_obj(VirtualMachine *vm, Obj *obj);
const char *obj_external_name(Obj *obj);

// Reported at the global's declaration, so a REPL session or reload refuses
// the input instead of exiting.
static noreturn void bad_macro_relocation(VirtualMachine *vm, Obj *var,
                                          const char *fmt, ...) {
    char    msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    if (var->tok)
        error_tok(vm, var->tok, "%s", msg);
    error("%s", msg);
}

// Apply relocations for macro global initializers that reference other
// globals or comptime functions. Must run after gen_function has assigned
// code_addr to every macro function (Step 2), since function-pointer table
// entries resolve to text-segment addresses. Patches vm->data_seg directly
// and never touches vm->compiler.data_relocs — these relocations are
// VM-internal and must not pollute the runtime bytecode relocation table.
// Globals from `stop` on are left alone (NULL: none).
static void apply_macro_global_relocations(VirtualMachine *vm,
                                           Obj *macro_prog, Obj **skip,
                                           int nskip, Obj *stop) {
    for (Obj *var = macro_prog; var && var != stop; var = var->next) {
        if (var->is_function)
            continue;
        bool skipped = false;
        for (int i = 0; i < nskip && !skipped; i++)
            skipped = skip[i] == var;
        if (skipped)
            continue;

        for (Relocation *rel = obj_init(var)->rel; rel; rel = rel->next) {
            if (!rel->label || !*rel->label)
                bad_macro_relocation(vm, var,
                                     "invalid macro function global relocation");

            Obj *target = find_macro_obj(macro_prog, *rel->label);
            if (!target)
                bad_macro_relocation(
                    vm, var,
                    "undefined macro function global relocation target: %s",
                    *rel->label);

            long long  data_offset = var->offset + rel->offset;
            long long *slot =
                (long long *)(macro_global_addr(vm, var) + rel->offset);
            if (target->is_function) {
                Obj *stub = obj_fn(target)->body
                                ? NULL
                                : pending_stub(vm, target->name);
                if (stub) {
                    // A pending site is a data segment offset.
                    if (var->is_tls)
                        error_tok(vm, var->tok,
                                  "comptime thread-local '%s' cannot point "
                                  "to '%s' before it is defined",
                                  var->name, target->name);
                    pending_record(vm, target->name, PS_DATA, data_offset,
                                   rel->addend);
                    *slot = cc_pc_to_byte_offset((Pc)obj_fn(stub)->code_addr) +
                            rel->addend;
                    continue;
                }
                if (!obj_fn(target)->body) {
                    // No comptime body: if the name is an FFI-registered host
                    // symbol, store the FFI dispatch token
                    // (CCCC_FFI_TOKEN_BASE - idx) so a call through the
                    // pointer resolves via CALLN, mirroring the runtime
                    // static-initializer path (apply_global_relocations,
                    // src/core/codegen_regalloc.c). The token is segment-
                    // independent, so no data reloc is recorded.
                    int ffi_idx = ffi_index_for_obj(vm, target);
                    Pc  intrinsic =
                        ffi_idx < 0 ? cc_intrinsic_stub_addr(vm, target) : 0;
                    if (intrinsic) {
                        *slot = cc_pc_to_byte_offset(intrinsic) + rel->addend;
                        continue;
                    }
                    if (ffi_idx < 0)
                        bad_macro_relocation(vm, var,
                                             "unsupported macro relocation to "
                                             "undefined function: %s",
                                             target->name);
                    *slot = CCCC_FFI_TOKEN_BASE - ffi_idx;
                    continue;
                }
                *slot = cc_pc_to_byte_offset((Pc)obj_fn(target)->code_addr) +
                        rel->addend;
            } else {
                *slot = (long long)(vm->data_seg + target->offset + rel->addend);
            }
        }
    }
}

// Reported at the declaration, so a REPL session or reload refuses the input
// instead of exiting.
static noreturn void no_comptime_body(VirtualMachine *vm, Obj *fn,
                                      bool address) {
    char       *fmt  = "undefined function%s in macro bytecode: '%s' -- "
                       "comptime code %s but no body is available to the "
                       "comptime pass; define it in a source file cccc is "
                       "given, or pull the definition in textually with "
                       "'#include \"file.c\"' inside a comptime block";
    const char *kind = address ? " address" : "";
    const char *use  = address ? "takes its address" : "calls it";
    if (fn->tok)
        error_tok(vm, fn->tok, fmt, kind, fn->name, use);
    error(fmt, kind, fn->name, use);
}

static void patch_macro_call_addresses(VirtualMachine *vm, Obj *macro_prog) {
    HashMap fns = index_macro_functions(macro_prog);
    for (int i = 0; i < vm->compiler.num_call_patches; i++) {
        Obj *fn     = vm->compiler.call_patches[i].function;
        Pc   loc    = vm->compiler.call_patches[i].location;
        Obj *fn_def = hashmap_get(&fns, fn->name);
        if (!fn_def) {
            // A direct call to an FFI-registered host symbol is emitted as
            // CALLF and records no call patch, so reaching here for one
            // should not happen -- but mirror the runtime patcher
            // (src/core/codegen_func.c) and skip it defensively rather than
            // hard-erroring on a name the comptime VM can in fact dispatch.
            if (ffi_index_for_obj(vm, fn) >= 0)
                continue;
            Obj *stub = pending_stub(vm, fn->name);
            if (stub) {
                pending_record(vm, fn->name, PS_CALL, loc, 0);
                vm->text_seg[loc] = (Pc)obj_fn(stub)->code_addr;
                continue;
            }
            hashmap_deinit_borrowed(&fns);
            no_comptime_body(vm, fn, false);
        }
        vm->text_seg[loc] = (Pc)obj_fn(fn_def)->code_addr;
    }

    for (int i = 0; i < vm->compiler.num_func_addr_patches; i++) {
        Obj *fn     = vm->compiler.func_addr_patches[i].function;
        Pc   loc    = vm->compiler.func_addr_patches[i].location;
        Obj *fn_def = hashmap_get(&fns, fn->name);
        if (!fn_def) {
            // Comptime code took the address of a function with no comptime
            // body. If it is an FFI-registered host symbol, store the FFI
            // dispatch token so CALLN can call it through the pointer,
            // exactly as the runtime function-address patch does
            // (src/core/codegen_func.c). There is deliberately no compile_only
            // deferral here: comptime bytecode executes in-process during
            // compilation, so an unresolved reference has no host linker to
            // fall through to -- it would be a wild jump when the comptime
            // function runs.
            int  ffi_idx = ffi_index_for_obj(vm, fn);
            Obj *stub    = pending_stub(vm, fn->name);
            if (stub) {
                pending_record(vm, fn->name, PS_ADDR, loc, 0);
                cc_write_i64_at(vm, loc,
                                cc_pc_to_byte_offset((Pc)obj_fn(stub)->code_addr));
                continue;
            }
            if (ffi_idx >= 0) {
                cc_write_i64_at(vm, loc, CCCC_FFI_TOKEN_BASE - ffi_idx);
                continue;
            }
            Pc intrinsic = cc_intrinsic_stub_addr(vm, fn);
            if (intrinsic) {
                cc_write_i64_at(vm, loc, cc_pc_to_byte_offset(intrinsic));
                continue;
            }
            hashmap_deinit_borrowed(&fns);
            no_comptime_body(vm, fn, true);
        }
        cc_write_i64_at(vm, loc, cc_pc_to_byte_offset((Pc)obj_fn(fn_def)->code_addr));
    }
    hashmap_deinit_borrowed(&fns);
}

// after the comptime program has been parsed, some of its file-scope
// declarations may be functions the comptime code calls but for which only a
// signature was ever spliced in (comptime_index_splice / forward the
// prototype range, never the body). Without a body those calls would fail at
// patch_macro_call_addresses with "no body ... available to the comptime
// pass". If the function is actually *defined* somewhere in the command-line
// input set, the comptime declaration index recorded that definition's full
// range (ComptimeDecl.def_end); splice the whole body in here so the call
// resolves -- matching what already does for declarations.
//
// Runs while in_macro_mode is still true (so spliced-in globals get
// data-segment storage in init_macro_globals and spliced-in bodies get
// codegen'd in Step 2), between compile_macro_program's find_macro_function
// verification loop and Step 1. Iterates to a fixed point: a freshly
// spliced body can itself call another not-yet-forwarded function. Bounded
// -- each productive round adds at least one body, and body_spliced /
// body_failed stop a decl being retried.
//
// Degrade, never regress: a body that cannot be parsed in the isolated
// comptime context leaves body_failed set and the signature in place; if
// the function is genuinely called, patch_macro_call_addresses then fires
// its (unchanged) diagnostic, exactly as before this pass existed.
static ComptimeDecl *find_comptime_fn_definition(VirtualMachine *vm,
                                                 const char     *name) {
    ComptimeDeclName *chain = hashmap_get2(&vm->compiler.comptime.comptime_decl_index,
                                           name, (int)strlen(name));
    ComptimeDecl     *pick  = NULL;
    // A session definition whose body is still to be expanded hides the
    // session's older ones, which come after it.
    bool              hidden = false;
    for (ComptimeDeclName *r = chain; r; r = r->next) {
        ComptimeDecl *d = r->decl;
        hidden |= d->body_pending && !d->def_last && d->from_session;
        if (!d->def_last || d->body_spliced || d->body_failed ||
            (hidden && d->from_session))
            continue;
        if (!pick)
            pick = d;
        // Prefer a definition in the primary file when several inputs define
        // the same name -- same tie-break comptime_index_splice applies.
        if (decl_is_primary(vm, d))
            return d;
    }
    return pick;
}

// Record every Obj referenced from `root`'s tree -- as a call, an address-of,
// or a bare mention -- into `refs` (int-keyed by Obj pointer). An ordinary-
// recursion walk would blow the host stack on a deep tree, so use an explicit
// worklist (the same lesson as the labels-as-values static walker);
// pointer identity on node->var catches every reference form (ND_FUNCALL's
// callee is an ND_VAR in its lhs, &fn is ND_ADDR over the same, a function-
// pointer table entry is a bare ND_VAR). `self` is never recorded -- a
// function mentioning its own name is not a forwarding trigger.
static void collect_node_refs(Node *root, Obj *self, HashMap *refs) {
    if (!root)
        return;
    Node  *inline_stack[64];
    Node **stack = inline_stack;
    int    cap = 64, top = 0;
    stack[top++] = root;
    while (top > 0) {
        Node *n = stack[--top];
        if (!n)
            continue;
        if (n->var && n->var != self)
            hashmap_put_int(refs, (long long)(intptr_t)n->var, (void *)1);
        Node *kids[] = {n->next,
                        n->lhs,
                        n->rhs,
                        node_ctl(n)->cond,
                        node_ctl(n)->then,
                        node_ctl(n)->els,
                        node_ctl(n)->init,
                        node_ctl(n)->inc,
                        n->body,
                        n->args};
        for (size_t i = 0; i < sizeof(kids) / sizeof(kids[0]); i++) {
            if (!kids[i])
                continue;
            if (top >= cap) {
                int    ncap  = cap * 2;
                Node **grown = (stack == inline_stack)
                                   ? malloc(ncap * sizeof(Node *))
                                   : realloc(stack, ncap * sizeof(Node *));
                if (!grown)
                    error("out of memory walking comptime program");
                if (stack == inline_stack)
                    memcpy(grown, inline_stack, cap * sizeof(Node *));
                stack = grown;
                cap   = ncap;
            }
            stack[top++] = kids[i];
        }
    }
    if (stack != inline_stack)
        free(stack);
}

// (re)build the reference sets from every comptime-program object whose
// outgoing references have not been harvested yet -- or that has gained a body
// since the last pass. function() (parse_decl.c) attaches a spliced body onto
// the existing in-scope prototype Obj, so an object first seen bodyless must
// be re-scanned once it acquires one, or its callees never become visible and
// transitive forwarding silently stops. `scanned` records 1 for "harvested
// while bodyless", 2 for "harvested with a body". Positive membership in
// `refs`/`ref_names` is permanent (nothing is ever removed from the comptime
// program), so this only ever adds -- replacing the old O(rounds x prototypes
// x program-nodes) re-walk (forwarding is still demand-driven;
// "do not speculatively forward an unreferenced prototype" rule is unchanged).
static void harvest_macro_prog_refs(Obj *macro_prog, HashMap *scanned,
                                    HashMap *refs, HashMap *ref_names) {
    for (Obj *o = macro_prog; o; o = o->next) {
        long long key = (long long)(intptr_t)o;
        // A function that has gained a body since the last pass must be
        // re-scanned for its own callees (function() attaches a spliced body
        // onto the in-scope prototype Obj). Non-functions carry no ->body and
        // their reference sources (init_expr, rel) are fixed after parse, so
        // they scan exactly once.
        void *want = (o->is_function && obj_fn(o)->body) ? (void *)2 : (void *)1;
        if (hashmap_get_int(scanned, key) == want)
            continue;
        if (o->is_function && obj_fn(o)->body)
            collect_node_refs(obj_fn(o)->body, o, refs);
        if (obj_init(o)->init_expr)
            collect_node_refs(obj_init(o)->init_expr, o, refs);
        // A comptime-side static function-pointer table names its
        // targets through relocations, with no Node behind the reference.
        for (Relocation *r = obj_init(o)->rel; r; r = r->next)
            if (r->label && *r->label)
                hashmap_put_borrowed(ref_names, *r->label, (void *)1);
        hashmap_put_int(scanned, key, want);
    }
}

// Parses the expanded or forwarded body of `fn` (a bodyless prototype in the
// comptime program) from `def` and re-reads the program head through
// `macro_prog`. False, with no trace left, if the body does not parse.
static bool splice_fn_body(VirtualMachine *vm, Obj *fn, ComptimeDecl *def,
                           Obj **macro_prog) {
    def->body_spliced = true;
    Token *materialized =
        materialize_comptime_range(vm, def->start, def->def_last->next,
                                   /*synth_semi=*/false);

    // This forwarding is speculative -- driven by a bodyless prototype
    // in the comptime program, not by a confirmed call -- so a splice
    // that fails must leave NO trace, or a body for a function nobody
    // calls could fail the whole compile. cc_parse_splice_range
    // restores scope/locals but not the error list or a partial Obj
    // prepended onto vm->compiler.globals, so snapshot both here and
    // rewind them on failure (mirrors the negative-test body rewind in
    // parse_decl.c).
    Obj          *globals_before = vm->compiler.globals;
    Obj           fn_before      = *fn;
    int           pre_err_count  = vm->error_count;
    CompileError *pre_err_tail   = vm->errors_tail;
    bool          ok = cc_parse_splice_range(vm, materialized);
    if (!ok) {
        def->body_failed  = true;
        def->body_spliced = false;
        // function() (parse_decl.c) may have attached the body (and
        // locals/params/is_definition/...) directly onto the
        // already-in-scope prototype Obj, which is NOT on the
        // globals-head being rewound below. Restore the whole struct
        // so a half-parsed error body can't reach Step-2 codegen
        //. fn->next is unchanged by the splice (new_gvar
        // prepends to the head, rewound separately), so a plain
        // whole-struct copy-back is safe.
        *fn                  = fn_before;
        vm->compiler.globals = globals_before;
        if (pre_err_tail)
            pre_err_tail->next = NULL;
        else
            vm->errors = NULL;
        vm->errors_tail = pre_err_tail;
        vm->error_count = pre_err_count;
        return false;
    }
    // new_gvar (parse_core.c) prepends, so re-read the head: the
    // spliced body (and any globals it declared) are now in front of
    // the pointer captured from parse(). function() may instead
    // attach the body to the existing in-scope prototype Obj, in
    // which case the head is unchanged -- re-reading is still
    // correct, and body_spliced (set above) is what actually stops
    // this decl being retried, so the fixed-point loop terminates
    // regardless.
    *macro_prog = vm->compiler.globals;
    return true;
}

// A definition whose body waits for the expansion walk, preferring the
// primary file as find_comptime_fn_definition does.
static ComptimeDecl *find_pending_decl(VirtualMachine *vm, const char *name) {
    ComptimeDeclName *chain = hashmap_get2(&vm->compiler.comptime.comptime_decl_index,
                                           name, (int)strlen(name));
    ComptimeDecl     *pick  = NULL;
    for (ComptimeDeclName *r = chain; r; r = r->next) {
        ComptimeDecl *d = r->decl;
        if (!d->body_pending || d->def_last || d->body_failed)
            continue;
        if (!pick)
            pick = d;
        if (decl_is_primary(vm, d))
            return d;
    }
    return pick;
}

// Gives the prototype `fn`, whose body is still to be expanded, a stub that
// reports the call. Patches that name `fn` point at it until the body is linked.
static bool add_pending_stub(VirtualMachine *vm, Obj *fn, Obj **macro_prog) {
    ComptimeDecl *decl = find_pending_decl(vm, fn->name);
    if (!decl || find_pending(vm, fn->name))
        return false;
    const char *stub_name = arena_format(vm, "__cccc_pending_%s", fn->name);
    const char *src       = arena_format(
        vm,
        "void %s(void) { __builtin_macro_error_at((Node *)0, \"comptime error: '%s' is "
        "called before its body is expanded\"); }\n",
        stub_name, fn->name);
    Token *toks = tokenize_string(vm, "<comptime-pending>", src);
    convert_pp_tokens(vm, toks);
    if (!cc_parse_splice_range(vm, toks))
        return false;
    *macro_prog = vm->compiler.globals;
    ComptimePending *p =
        arena_alloc(&vm->compiler.parser_arena, sizeof *p);
    *p = (ComptimePending){.next = cc_tooling(vm)->comptime_pending,
                           .name = fn->name,
                           .decl = decl,
                           .stub = find_macro_function(*macro_prog, stub_name)};
    cc_tooling(vm)->comptime_pending = p;
    return true;
}

typedef struct {
    VirtualMachine *vm;
    Obj            *prog;
    HashMap        *ref_names;
    bool            spliced;
} OutsideRefs;

// A function comptime code names through a scope below the comptime program
// (a REPL session's): its signature is spliced in from the index, so the
// sweep below forwards the body and the patches find it by name.
static int declare_outside_fn_iter(char *key, int keylen, void *val,
                                   void *data) {
    (void)keylen;
    (void)val;
    OutsideRefs *w  = data;
    Obj         *fn = (Obj *)key;
    if (!fn->is_function || fn->is_macro_program_global ||
        hashmap_get(w->ref_names, fn->name) ||
        find_macro_function(w->prog, fn->name) ||
        ffi_index_for_obj(w->vm, fn) >= 0 ||
        (!find_comptime_fn_definition(w->vm, fn->name) &&
         !find_pending_decl(w->vm, fn->name)))
        return 0;
    hashmap_put_borrowed(w->ref_names, fn->name, (void *)1);
    w->spliced |= comptime_index_splice(
        w->vm, &w->vm->compiler.comptime.comptime_decl_index, fn->name,
        (int)strlen(fn->name), 1u << CDK_PROTO);
    return 0;
}

static void splice_missing_macro_fn_bodies(VirtualMachine *vm,
                                           Obj           **macro_prog) {
    // Cross-round memos (all local, freed on exit; none may live on an Obj --
    // a failed splice does `*fn = fn_before`, silently reverting Obj fields).
    // `scanned`/`refs` are int-keyed by pointer, `ref_names` string-keyed by
    // borrowed relocation label, `no_def` int-keyed by prototype Obj for a
    // name the one-shot comptime decl index has no definition for (that NULL
    // result can never later become non-NULL -- cc_comptime_index_build runs
    // once).
    HashMap scanned = {}, refs = {}, ref_names = {}, no_def = {};
    for (;;) {
        // Harvest only at the top of a round, never mid-round: a failed
        // splice transiently prepends half-parsed objects onto
        // vm->compiler.globals before rewinding them, and harvesting those
        // would seed `refs` with references that do not exist -- resurrecting
        // exactly the speculative forwarding removed. A successful
        // splice's new body is simply picked up on the next round.
        harvest_macro_prog_refs(*macro_prog, &scanned, &refs, &ref_names);
        OutsideRefs outside = {vm, *macro_prog, &ref_names, false};
        hashmap_foreach(&refs, declare_outside_fn_iter, &outside);
        if (outside.spliced)
            *macro_prog = vm->compiler.globals;
        bool progress = false;
        for (Obj *fn = *macro_prog; fn; fn = fn->next) {
            if (!fn->is_function || obj_fn(fn)->body)
                continue;
            if (!hashmap_get_int(&refs, (long long)(intptr_t)fn) &&
                !hashmap_get(&ref_names, fn->name))
                continue;
            if (hashmap_get_int(&no_def, (long long)(intptr_t)fn))
                continue;
            ComptimeDecl *def = find_comptime_fn_definition(vm, fn->name);
            if (!def) {
                if (!find_macro_function(*macro_prog, fn->name) &&
                    cc_bind_extern(vm, fn) >= 0)
                    continue;
                hashmap_put_int(&no_def, (long long)(intptr_t)fn, (void *)1);
                progress |= add_pending_stub(vm, fn, macro_prog);
                continue;
            }

            if (!splice_fn_body(vm, fn, def, macro_prog))
                continue;
            progress = true;
        }
        if (!progress)
            break;
    }
    // No map owns its keys (int keys are raw values; ref_names keys are
    // borrowed relocation labels), so the borrowed-deinit is correct for all.
    hashmap_deinit_borrowed(&scanned);
    hashmap_deinit_borrowed(&refs);
    hashmap_deinit_borrowed(&ref_names);
    hashmap_deinit_borrowed(&no_def);
}

// Compiles the body of `pd` into the comptime program starting at `old_head`,
// whose objects compiled before are in `known`.
static void compile_pending_body(VirtualMachine *vm, ComptimePending *pd,
                                 Obj *old_head, HashMap *known) {
    Obj *prog = old_head;
    vm->compiler.globals = prog;
    Obj *proto = NULL;
    for (Obj *o = prog; o && !proto; o = o->next)
        if (o->is_function && !obj_fn(o)->body && !strcmp(o->name, pd->name))
            proto = o;

    if (proto && splice_fn_body(vm, proto, pd->decl, &prog)) {
        splice_missing_macro_fn_bodies(vm, &prog);

        int n_new = 0;
        for (Obj *o = prog; o; o = o->next)
            n_new += !o->is_function &&
                     !hashmap_get_int(known, (long long)(intptr_t)o);
        Obj **fresh = arena_alloc(&vm->compiler.parser_arena,
                                  (size_t)(n_new + 1) * sizeof *fresh);
        int   i     = n_new;
        for (Obj *o = prog; o; o = o->next)
            if (!o->is_function &&
                !hashmap_get_int(known, (long long)(intptr_t)o))
                fresh[--i] = o;
        for (i = 0; i < n_new; i++)
            alloc_macro_global(vm, fresh[i]);

        for (Obj *o = prog; o; o = o->next)
            if (o->is_function && obj_fn(o)->body &&
                hashmap_get_int(known, (long long)(intptr_t)o) != (void *)2)
                gen_function(vm, o);
        cc_asm_passthru_flush(vm);
        cc_free_local_sets(vm, prog);
        apply_macro_global_relocations(vm, prog, NULL, 0, old_head);
        patch_macro_call_addresses(vm, prog);

        Obj *def = find_macro_function(prog, pd->name);
        if (def) {
            long long to = cc_pc_to_byte_offset((Pc)obj_fn(def)->code_addr);
            for (int k = 0; k < pd->nsites; k++) {
                PendingSite *site = &pd->sites[k];
                if (site->kind == PS_CALL)
                    vm->text_seg[site->loc] = (Pc)obj_fn(def)->code_addr;
                else if (site->kind == PS_ADDR)
                    cc_write_i64_at(vm, site->loc, to);
                else {
                    long long value = to + site->addend;
                    memcpy(vm->data_seg + site->loc, &value, sizeof value);
                }
            }
            for (ComptimePending **pp = &cc_tooling(vm)->comptime_pending; *pp;
                 pp                   = &(*pp)->next)
                if (*pp == pd) {
                    *pp = pd->next;
                    break;
                }
        }
        cc_tooling(vm)->macro_prog = prog;
    }
}

// The body of the pending function `pd` is expanded: adds it to the compiled
// comptime program and points everything that waited on it at the new code. A
// body that does not parse stays pending. An error restores the compiler state
// before it reaches the caller's handler.
static void link_pending_body(VirtualMachine *vm, ComptimePending *pd) {
    Obj *old_head = cc_tooling(vm)->macro_prog;
    if (!old_head)
        return;

    HashMap known = {};
    for (Obj *o = old_head; o; o = o->next)
        hashmap_put_int(&known, (long long)(intptr_t)o,
                        o->is_function && obj_fn(o)->body ? (void *)2
                                                          : (void *)1);

    Obj  *saved_locals                = vm->compiler.locals;
    Obj  *saved_current_fn            = vm->compiler.current_fn;
    Obj  *saved_globals               = vm->compiler.globals;
    int   saved_num_call_patches      = vm->compiler.num_call_patches;
    int   saved_num_func_addr_patches = vm->compiler.num_func_addr_patches;
    bool  saved_in_macro_mode         = vm->compiler.comptime.in_macro_mode;
    jmp_buf *saved_jb                 = vm->error_jmp_buf;
    vm->compiler.comptime.in_macro_mode         = true;
    vm->compiler.locals                = NULL;
    vm->compiler.current_fn            = NULL;
    vm->compiler.num_call_patches      = 0;
    vm->compiler.num_func_addr_patches = 0;

    jmp_buf jb;
    bool    failed    = false;
    vm->error_jmp_buf = &jb;
    if (setjmp(jb) == 0)
        compile_pending_body(vm, pd, old_head, &known);
    else
        failed = true;
    hashmap_deinit_borrowed(&known);

    vm->error_jmp_buf                  = saved_jb;
    vm->compiler.comptime.in_macro_mode         = saved_in_macro_mode;
    vm->compiler.locals                = saved_locals;
    vm->compiler.current_fn            = saved_current_fn;
    vm->compiler.globals               = saved_globals;
    vm->compiler.num_call_patches      = saved_num_call_patches;
    vm->compiler.num_func_addr_patches = saved_num_func_addr_patches;
    if (failed) {
        if (!saved_jb)
            exit(1);
        longjmp(*saved_jb, 1);
    }
}

// hashmap_foreach callback: delete the key from the macros table so that
// include guard macros are not visible during the comptime preprocessing pass.
// This allows shared-block headers (and their transitive includes) to be fully
// re-included in the comptime context. The macro table is already snapshotted
// before compile_macro_program runs and is restored afterward.
// A comptime global's function-pointer slot, noted before the comptime code
// moves so the slot can follow it.
typedef struct {
    long long *slot;
    long long  old_value;
    Obj       *target;
    long long  addend;
} MacroFnSlot;

typedef struct {
    MacroFnSlot *slots;
    int          count, cap;
    Obj        **fns; // `prog`'s defined functions, for matching stored values
    int          nfns;
} FnSlotScan;

static void add_fn_slot(VirtualMachine *vm, FnSlotScan *sc, long long *slot,
                        long long old_value, Obj *target, long long addend) {
    for (int i = 0; i < sc->count; i++)
        if (sc->slots[i].slot == slot)
            return;
    if (sc->count == sc->cap) {
        int          cap = sc->cap ? sc->cap * 2 : 16;
        MacroFnSlot *n =
            arena_alloc(&vm->compiler.parser_arena, (size_t)cap * sizeof *n);
        if (sc->count)
            memcpy(n, sc->slots, (size_t)sc->count * sizeof *n);
        sc->slots = n;
        sc->cap   = cap;
    }
    sc->slots[sc->count++] = (MacroFnSlot){slot, old_value, target, addend};
}

// Notes every function-pointer-typed word of an object of type `ty` at `addr`
// that holds a function's entry address, however it got there.
static void scan_fn_ptr_words(VirtualMachine *vm, FnSlotScan *sc, Type *ty,
                              char *addr) {
    if (!ty)
        return;
    switch (ty->kind) {
        case TY_PTR:
            if (ty->base && ty->base->kind == TY_FUNC) {
                long long *slot = (long long *)addr;
                for (int i = 0; i < sc->nfns; i++)
                    if (*slot ==
                        cc_pc_to_byte_offset((Pc)obj_fn(sc->fns[i])->code_addr)) {
                        add_fn_slot(vm, sc, slot, *slot, sc->fns[i], 0);
                        break;
                    }
            }
            break;
        case TY_ARRAY:
            if (ty->base && ty->base->size > 0)
                for (int i = 0; i < ty->array_len; i++)
                    scan_fn_ptr_words(vm, sc, ty->base,
                                      addr + (long long)i * ty->base->size);
            break;
        case TY_STRUCT:
        case TY_UNION:
            for (Member *m = type_agg(ty)->members; m; m = m->next)
                if (!m->is_bitfield)
                    scan_fn_ptr_words(vm, sc, m->ty, addr + m->offset);
            break;
        default:
            break;
    }
}

// The function-pointer slots of `prog`'s globals that hold a function's
// current address: those an initializer relocated, and any other pointer of
// function type, struct member or array element that comptime code stored
// while running. A pointer kept as another type, or in the heap, is not
// found. Arena-allocated; returns the count through `n`.
static MacroFnSlot *collect_fn_slots(VirtualMachine *vm, Obj *prog, int *n) {
    FnSlotScan sc = {0};
    for (Obj *fn = prog; fn; fn = fn->next)
        sc.nfns += fn->is_function && obj_fn(fn)->body;
    sc.fns = arena_alloc(&vm->compiler.parser_arena,
                         (size_t)(sc.nfns + 1) * sizeof *sc.fns);
    int i  = 0;
    for (Obj *fn = prog; fn; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body)
            sc.fns[i++] = fn;

    for (Obj *var = prog; var; var = var->next) {
        if (var->is_function)
            continue;
        for (Relocation *rel = obj_init(var)->rel; rel; rel = rel->next) {
            Obj *target = rel->label && *rel->label
                              ? find_macro_obj(prog, *rel->label)
                              : NULL;
            if (!target || !target->is_function || !obj_fn(target)->body)
                continue;
            add_fn_slot(vm, &sc,
                        (long long *)(macro_global_addr(vm, var) + rel->offset),
                        cc_pc_to_byte_offset((Pc)obj_fn(target)->code_addr) +
                            rel->addend,
                        target, rel->addend);
        }
        scan_fn_ptr_words(vm, &sc, var->ty, macro_global_addr(vm, var));
    }
    *n = sc.count;
    return sc.slots;
}

// Compile all macro functions and comptime helpers as one compile-time program
// so macro bytecode can make ordinary function calls across the whole set.
// Shared failure-path teardown for compile_macro_program: unwinds every bit
// of compiler state it pushed before attempting to compile the macro
// program, so a failed comptime compile leaves the runtime TU exactly as it
// would have been without the attempt. Used by all three of that function's
// abort points (parse-returned-NULL, a captured MacroFn missing from the
// parsed program, and -- the comptime program having collected
// parse/type errors via error_tok_recover despite parse() still returning a
// non-NULL tree).
static void restore_macro_compile_state(VirtualMachine *vm, Obj *saved_locals,
                                        Obj *saved_current_fn,
                                        Obj *saved_globals, Scope *saved_scope,
                                        int     saved_num_call_patches,
                                        int     saved_num_func_addr_patches,
                                        HashMap saved_macros) {
    vm->compiler.locals     = saved_locals;
    vm->compiler.current_fn = saved_current_fn;
    vm->compiler.globals    = saved_globals;
    for (Scope *sc = vm->compiler.scope; sc != saved_scope; sc = sc->next) {
        free_scope_maps(sc);
    }
    vm->compiler.scope                 = saved_scope;
    vm->compiler.comptime.in_macro_mode         = false;
    vm->compiler.num_call_patches      = saved_num_call_patches;
    vm->compiler.num_func_addr_patches = saved_num_func_addr_patches;
    vm->compiler.comptime.has_macro_snapshot    = false;
    hashmap_restore(&vm->compiler.macros, saved_macros);
}

// With `rl`, rebuilds the program of a live session: its globals keep their
// storage where they match the old program, and the code made for the
// initializers is given back. Installs the new program as macro_prog.
static bool is_reflect_ptr(Type *ty, const char *tag) {
    return ty->kind == TY_PTR && is_reflect_struct(ty->base, tag);
}

// The first fixed parameter from `first` (0-based) that is not `Node *`, its
// index in *at; NULL when there is none.
static Type *non_node_param(MacroFn *pm, int first, int *at) {
    Type *param = pm->compiled_fn->ty->params;
    for (int i = 0; param && (!pm->is_variadic || i < pm->fixed_param_count);
         param = param->next, i++)
        if (i >= first && !is_reflect_ptr(param, "Node")) {
            *at = i;
            return param;
        }
    return NULL;
}

// `tok` carrying a note that names where `obj` is defined, for the error
// reported at it.
static Token *with_object_note(VirtualMachine *vm, Token *tok, Obj *obj) {
    ExpansionFrame *frame =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ExpansionFrame));
    frame->kind     = EXPANSION_DEFINITION;
    frame->name     = obj->name;
    frame->call_tok = obj->tok;
    frame->parent   = tok_rare(tok)->expansion ? tok_rare(tok)->expansion
                                               : vm->compiler.comptime.expansion_stack;
    Token *copy     = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    token_assign(vm, copy, tok);
    copy->next                       = NULL;
    tok_rare_mut(vm, copy)->expansion = frame;
    return copy;
}

static Token *with_definition_note(VirtualMachine *vm, Token *tok,
                                   MacroFn *pm) {
    return with_object_note(vm, tok, pm->compiled_fn);
}

static void report_non_node_param(VirtualMachine *vm, Token *tok, MacroFn *pm,
                                  Type *param, int at, const char *what) {
    Token *name = param->param_name;
    error_tok(vm, tok,
              "parameter %d%s%.*s%s of comptime function '%s' is not "
              "'Node *'; %s passes each argument as a Node *",
              at + 1, name ? " ('" : "", name ? name->len : 0,
              name ? name->loc : "", name ? "')" : "", pm->name, what);
}

// An attribute handler takes the target, then each argument as a Node *.
static void check_attribute_handler(VirtualMachine *vm, MacroFn *pm) {
    Type *first = pm->compiled_fn->ty->params;
    Token *tok  = pm->compiled_fn->tok;
    if (!first || (pm->is_variadic && pm->fixed_param_count == 0) ||
        !is_reflect_ptr(first, "AttrTarget"))
        error_tok(vm, tok,
                  "attribute handler '%s' must take 'AttrTarget *' as its "
                  "first parameter",
                  pm->name);
    int   at;
    Type *param = non_node_param(pm, 1, &at);
    if (param)
        report_non_node_param(vm, tok, pm, param, at, "an attribute");
}

static void check_struct_functions_handler(VirtualMachine *vm, MacroFn *pm) {
    Type *owner = pm->compiled_fn->ty->params;
    Type *name  = owner ? owner->next : NULL;
    Type *fns   = name ? name->next : NULL;
    if (pm->is_variadic || !fns || fns->next || !is_reflect_ptr(owner, "Type") ||
        !is_reflect_ptr(name, "Token") || !is_reflect_ptr(fns, "TokenSeq") ||
        !is_reflect_ptr(pm->compiled_fn->ty->return_ty, "TokenSeq"))
        error_tok(vm, pm->compiled_fn->tok,
                  "struct_functions handler '%s' must be declared "
                  "'TokenSeq *%s(Type *, Token *, TokenSeq *)'",
                  pm->name, pm->name);
}

// Preprocesses the comptime program, with the warnings the caller has turned
// off. What it read is something every input that queued an include depends
// on.
static Token *expand_comptime_program(VirtualMachine *vm, MacroFn **macros,
                                      int count) {
    // Isolate the comptime preprocessing from the runtime's include guard state
    // so that shared-block headers (and any transitive dependencies) can be
    // fully re-included in the comptime context. The runtime preprocessing is
    // already complete at this point, so modifying these maps does not affect
    // runtime code. The macro table is already snapshotted by the caller and
    // will be restored, so undeclaring guard macros here is safe.
    HashMap saved_pragma_once    = vm->compiler.pragma_once;
    HashMap saved_include_guards = vm->compiler.include_guards;
    vm->compiler.pragma_once     = (HashMap){};
    vm->compiler.include_guards  = (HashMap){};
    HashMap *outer_deps = cc_deps_begin(vm, NULL);

    Token head = {};
    append_comptime_program(vm, &head, macros, count);

    cc_deps_add_comptime(vm, outer_deps);
    // Restore include guard state; the comptime-specific maps own their key
    // copies (via hashmap_put) so must be freed with hashmap_deinit, not
    // _borrowed.
    hashmap_deinit(&vm->compiler.pragma_once);
    hashmap_deinit(&vm->compiler.include_guards);
    vm->compiler.pragma_once    = saved_pragma_once;
    vm->compiler.include_guards = saved_include_guards;
    return head.next;
}

// FNV-1a over what the tokens say, not where: the synthesized initializer
// function, last in the program, is left out, as it depends on which variables
// keep their values.
static uint64_t hash_comptime_tokens(Token *tok) {
    uint64_t h = 1469598103934665603ULL;
    for (; tok && tok->kind != TK_EOF; tok = tok->next) {
        if (tok->file && !strcmp(tok->file->name, "<comptime-init-fn>"))
            break;
        for (int i = 0; i < tok->len; i++)
            h = (h ^ (unsigned char)tok->loc[i]) * 1099511628211ULL;
        h = (h ^ 0x100) * 1099511628211ULL;
    }
    return h;
}

// The hash a rebuild now would record.
static uint64_t current_comptime_hash(VirtualMachine *vm) {
    int count = 0;
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next)
        count++;
    MacroFn **macros = alloca((size_t)(count + 1) * sizeof *macros);
    int       idx    = count - 1;
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next)
        macros[idx--] = pm;

    vm->compiler.comptime.macro_snapshot_backup =
        hashmap_snapshot(&vm->compiler.macros);
    vm->compiler.comptime.has_macro_snapshot = true;
    vm->compiler.comptime.in_macro_mode = true;
    Obj *saved_current_fn               = vm->compiler.current_fn;
    vm->compiler.current_fn             = NULL;
    uint64_t saved_warnings = vm->compiler.warnings;
    uint64_t saved_werror   = vm->compiler.warning_errors;
    vm->compiler.warnings       = 0;
    vm->compiler.warning_errors = 0;
    uint64_t hash =
        hash_comptime_tokens(expand_comptime_program(vm, macros, count));
    vm->compiler.warnings       = saved_warnings;
    vm->compiler.warning_errors = saved_werror;
    vm->compiler.current_fn     = saved_current_fn;
    vm->compiler.comptime.in_macro_mode      = false;
    vm->compiler.comptime.has_macro_snapshot = false;
    hashmap_restore(&vm->compiler.macros,
                    vm->compiler.comptime.macro_snapshot_backup);
    return hash;
}

// Marks the kept variables that lost their storage for initialization, and
// says whether there were any.
static bool reinit_moved_vars(VirtualMachine *vm, Obj *prog, Obj **kept,
                              int n_kept) {
    bool any = false;
    for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv;
         cv = cv->next) {
        if (!cv->keep_value || !comptime_var_uses_init_fn(cv))
            continue;
        Obj *var   = find_macro_global(prog, cv->name);
        bool found = !var;
        for (int i = 0; i < n_kept && !found; i++)
            found = kept[i] == var;
        if (!found) {
            cv->keep_value = false;
            any            = true;
        }
    }
    return any;
}

static bool compile_macro_program_ex(VirtualMachine    *vm,
                                     CcComptimeReload *rl) {
    int count = 0;
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next)
        count++;
    bool parse_only = rl && rl->parse_only;
    if (count == 0 && !parse_only)
        return true;

    MacroFn **macros = alloca(count * sizeof(MacroFn *));
    int       idx    = count - 1;
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next)
        macros[idx--] = pm;

    Obj   *saved_locals                = vm->compiler.locals;
    Obj   *saved_current_fn            = vm->compiler.current_fn;
    Obj   *saved_globals               = vm->compiler.globals;
    Scope *saved_scope                 = vm->compiler.scope;
    int    saved_num_call_patches      = vm->compiler.num_call_patches;
    int    saved_num_func_addr_patches = vm->compiler.num_func_addr_patches;
    // Snapshot the preprocessor macro table so that #define directives emitted
    // by reflection.h, comptime-only includes, or comptime function bodies do
    // not persist into the runtime translation unit after this pass completes.
    // The snapshot is taken before isolation so the runtime TU always gets its
    // full original macro state back regardless of what the comptime pass does.
    vm->compiler.comptime.macro_snapshot_backup = hashmap_snapshot(&vm->compiler.macros);
    vm->compiler.comptime.has_macro_snapshot    = true;
    HashMap saved_macros               = vm->compiler.comptime.macro_snapshot_backup;

    vm->compiler.comptime.in_macro_mode         = true;
    vm->compiler.locals                = NULL;
    vm->compiler.globals               = NULL;
    vm->compiler.num_call_patches      = 0;
    vm->compiler.num_func_addr_patches = 0;
    // A reload finds the last generated function here, which would parse the
    // comptime functions as nested in it.
    vm->compiler.current_fn            = NULL;

    uint64_t saved_warnings     = vm->compiler.warnings;
    uint64_t saved_werror       = vm->compiler.warning_errors;
    vm->compiler.warnings       = 0;
    vm->compiler.warning_errors = 0;
    int saved_error_count = vm->error_count;
    Token *tokens         = expand_comptime_program(vm, macros, count);
    uint64_t hash         = hash_comptime_tokens(tokens);
    tokens                = cc_lower_token_quotes(vm, tokens);
    Obj *macro_prog             = parse(vm, tokens);
    vm->compiler.warnings       = saved_warnings;
    vm->compiler.warning_errors = saved_werror;
    // Types, enums and operators alone make no object.
    if ((!macro_prog && !parse_only) || vm->error_count > saved_error_count) {
        restore_macro_compile_state(
            vm, saved_locals, saved_current_fn, saved_globals, saved_scope,
            saved_num_call_patches, saved_num_func_addr_patches, saved_macros);
        return false;
    }
    if (parse_only) {
        restore_macro_compile_state(
            vm, saved_locals, saved_current_fn, saved_globals, saved_scope,
            saved_num_call_patches, saved_num_func_addr_patches, saved_macros);
        return true;
    }
    vm->compiler.comptime.macro_context_scope = vm->compiler.scope;

    for (int i = 0; i < count; i++) {
        Obj *func = find_macro_function(macro_prog, macros[i]->name);
        if (!func) {
            if (vm->debug_vm)
                fprintf(stderr,
                        "Could not find macro function '%s' after parsing\n",
                        macros[i]->name);
            restore_macro_compile_state(
                vm, saved_locals, saved_current_fn, saved_globals, saved_scope,
                saved_num_call_patches, saved_num_func_addr_patches,
                saved_macros);
            return false;
        }
        macros[i]->compiled_fn = func;
        macros[i]->is_compiled = true;
    }
    for (int i = 0; i < count; i++)
        if (macros[i]->is_attribute_handler)
            check_attribute_handler(vm, macros[i]);
        else if (macros[i]->takes_struct_functions)
            check_struct_functions_handler(vm, macros[i]);

    // pull in the bodies of ordinary functions the comptime code
    // calls but only has a signature for (definitions living in another
    // command-line input file, or reached only via a declaration-only
    // header). Must run before Step 1 so any globals those bodies declare
    // get data-segment storage, and before Step 2 so the bodies get
    // codegen'd. Updates macro_prog in place -- the spliced declarations
    // prepend onto vm->compiler.globals.
    splice_missing_macro_fn_bodies(vm, &macro_prog);

    // Step 1: allocate data segment storage for all globals and memcpy any
    //         constant initializer bytes (init_data path).
    Obj **kept   = NULL;
    int   n_kept = 0;
    if (rl) {
        n_kept = rebuild_macro_globals(vm, macro_prog, rl->prog, &kept);
        // A kept variable whose layout changed has fresh storage, so it needs
        // its initializer: build again with it.
        if (reinit_moved_vars(vm, macro_prog, kept, n_kept)) {
            restore_macro_compile_state(
                vm, saved_locals, saved_current_fn, saved_globals, saved_scope,
                saved_num_call_patches, saved_num_func_addr_patches,
                saved_macros);
            return compile_macro_program_ex(vm, rl);
        }
    } else
        init_macro_globals(vm, macro_prog);

    // Function-pointer slots of the globals that are kept follow the code to
    // its new place.
    MacroFnSlot *old_slots = NULL;
    int          n_slots   = 0;
    if (rl) {
        old_slots = collect_fn_slots(vm, rl->prog, &n_slots);
        cc_code_mark_begin(vm, &rl->code);
        vm->compiler.comptime.comptime_on_live_stack = true;
    }

    // The RETBUF pool must exist before any comptime function body executes a
    // struct/union/wide-_BitInt-returning call or return statement.
    // compile_macro_program() codegens comptime bodies directly via
    // gen_function() below rather than going through gen() or
    // cc_repl_compile_new(), so neither of those existing call sites cover
    // this pass -- without this, RETBUF faults with "return buffer pool was
    // never allocated" the first time a comptime function returns an
    // aggregate by value. Idempotent, so harmless if gen() already ran.
    cc_alloc_return_buffer_pool(vm);

    // Step 2: generate bytecode for all functions, including the synthesized
    //         __builtin_comptime_init helper produced by
    //         expand_comptime_program.
    for (Obj *fn = macro_prog; fn; fn = fn->next) {
        if (fn->is_function && obj_fn(fn)->body)
            gen_function(vm, fn);
    }
    cc_asm_passthru_flush(vm);
    cc_free_local_sets(vm, macro_prog);

    // Step 3: apply global relocations now that every macro function has a
    //         code_addr, so static initializer tables can reference comptime
    //         function addresses.
    apply_macro_global_relocations(vm, macro_prog, kept, n_kept, NULL);

    // Step 4: patch call addresses so __builtin_comptime_init can call comptime
    // fns.
    patch_macro_call_addresses(vm, macro_prog);

    // Step 5: run __builtin_comptime_init to evaluate scalar comptime var
    //         initializers. This writes results into the data
    //         segment via normal VM store instructions.
    run_comptime_var_initializers(vm, macro_prog);

    // Step 6: read comptime var values out of the data segment.
    evaluate_comptime_vars(vm, macro_prog);

    if (rl) {
        for (int i = 0; i < n_slots; i++) {
            Obj *target = find_macro_obj(macro_prog, old_slots[i].target->name);
            if (*old_slots[i].slot == old_slots[i].old_value && target &&
                target->is_function && obj_fn(target)->body)
                *old_slots[i].slot =
                    cc_pc_to_byte_offset((Pc)obj_fn(target)->code_addr) +
                    old_slots[i].addend;
        }
        cc_code_mark_end(vm, &rl->code, count, 0);
        rl->code.confined                   = true;
        vm->compiler.comptime.comptime_on_live_stack = false;
        cc_code_discard(vm, &rl->code);
        rl->code = (CcCodeMark){0};
    }

    vm->compiler.locals                = saved_locals;
    vm->compiler.current_fn            = saved_current_fn;
    vm->compiler.globals               = saved_globals;
    vm->compiler.scope                 = saved_scope;
    vm->compiler.comptime.in_macro_mode         = false;
    vm->compiler.num_call_patches      = saved_num_call_patches;
    vm->compiler.num_func_addr_patches = saved_num_func_addr_patches;
    vm->compiler.comptime.has_macro_snapshot    = false;
    hashmap_restore(&vm->compiler.macros, saved_macros);
    cc_tooling(vm)->macro_prog    = macro_prog;
    cc_tooling(vm)->comptime_hash = hash;
    if (rl) {
        // A new shadow reaches the runtime data with the definitions the
        // reload compiles.
        for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next) {
            Obj *shadow = cv->ptr_obj;
            if (!shadow || shadow->next || !shadow->is_macro_generated)
                continue;
            bool known = false;
            for (int i = 0; i < rl->var_count && !known; i++)
                known = rl->var_saved[i].ptr_obj == shadow;
            if (known)
                continue;
            shadow->next         = vm->compiler.globals;
            vm->compiler.globals = shadow;
        }
    }
    // each ComptimeVar's shadow Obj (cv->ptr_obj,
    // make_comptime_shadow_obj above) used to be prepended here onto
    // vm->compiler.globals -- the *scratch* per-TU list, not the durable
    // macro_globals chain main.c splices into merged_prog before this ever
    // runs (cc_expand_macros -> compile_all_macros -> compile_macro_program
    // is the only caller, and it fires after that splice). The shadow
    // therefore never reached codegen's data-segment offset-allocation
    // loop (codegen_func.c, which walks `prog`), so its offset stayed 0
    // and every GetComptimePtr() result silently aliased the same address
    // -- a wrong answer on the plain VM path, not just a a native build gap.
    // Linking now happens in cc_expand_macros() itself, once prog is known.

    if (vm->debug_vm) {
        for (int i = 0; i < count; i++) {
            printf("Compiled compile-time function '%s' at code address %lld\n",
                   macros[i]->name, obj_fn(macros[i]->compiled_fn)->code_addr);
        }
    }

    return true;
}

static bool compile_macro_program(VirtualMachine *vm) {
    return compile_macro_program_ex(vm, NULL);
}

// a bodyless `[[cccc::comptime]] ret name(params);` declaration is a
// no-op (forward declarations are unnecessary -- compile_all_macros already
// emits prototypes for every captured function before any definition). But
// if the name was never captured with an attributed definition, that's a
// mistake worth flagging rather than silently compiling nothing. Called from
// both compile_all_macros (the lazy, call-triggered path) and the top of
// cc_execute_inline_macros (which also runs when macro_fns is empty --
// otherwise a declared-but-unused, entirely bodyless comptime function would
// never be checked at all).
static void check_comptime_decls_defined(VirtualMachine *vm) {
    for (ComptimeDeclRecord *d = vm->compiler.comptime.comptime_decls; d; d = d->next) {
        bool defined = false;
        for (MacroFn *p = vm->compiler.comptime.macro_fns; p; p = p->next) {
            if (p->is_macro_entry && strcmp(p->name, d->name) == 0) {
                defined = true;
                break;
            }
        }
        if (!defined)
            error_tok(vm, d->tok,
                      "comptime function '%s' declared but never defined",
                      d->name);
    }
}

// Compile all macro functions and comptime helpers (idempotent)
static void compile_all_macros(VirtualMachine *vm) {
    if (cc_tooling(vm)->no_comptime)
        return;

    check_comptime_decls_defined(vm);

    if (!vm->compiler.comptime.macro_fns)
        return;
    // Guard: compile once even if called from both the pre-parse inline phase
    // and the post-parse cc_expand_macros phase.
    if (cc_tooling(vm)->macro_fns_compiled)
        return;
    cc_tooling(vm)->macro_fns_compiled = true;

    if (vm->debug_vm)
        printf("Compiling %d compile-time function(s)...\n", ({
                   int n = 0;
                   for (MacroFn *p = vm->compiler.comptime.macro_fns; p; p = p->next)
                       n++;
                   n;
               }));

    // Register reflection API as FFI
    register_reflection_ffi(vm);

    // compile_macro_program's own failure paths (including the
    // collected-error check) already report the real diagnostics via the
    // normal error-collection mechanism, printed in source order once the
    // caller reaches cc_print_all_errors. Printing a generic warning here
    // too puts a content-free banner ahead of (and out of order with) the
    // actual errors it's describing; keep it debug-only.
    // The comptime program's parse starts a declaration map of its own; a
    // handler run mid-file must leave the unit's behind.
    HashMap decl_map             = vm->compiler.global_decl_map;
    vm->compiler.global_decl_map = (HashMap){0};
    if (!compile_macro_program(vm) && vm->debug_vm)
        fprintf(stderr, "Warning: Failed to compile macro functions\n");
    hashmap_deinit(&vm->compiler.global_decl_map);
    vm->compiler.global_decl_map = decl_map;
}

// Generate the retained comptime program's code again, at the top of the text
// segment and under `mark`. The globals keep their storage and values; only
// function-pointer slots that still hold a function's old address follow it.
// Returns the number of functions generated.
static int regen_macro_program(VirtualMachine *vm, CcCodeMark *mark) {
    Obj *prog       = cc_tooling(vm)->macro_prog;

    int          nslots     = 0;
    MacroFnSlot *slots      = collect_fn_slots(vm, prog, &nslots);

    Obj   *saved_locals                = vm->compiler.locals;
    Obj   *saved_current_fn            = vm->compiler.current_fn;
    Obj   *saved_globals               = vm->compiler.globals;
    int    saved_num_call_patches      = vm->compiler.num_call_patches;
    int    saved_num_func_addr_patches = vm->compiler.num_func_addr_patches;
    bool   saved_in_macro_mode         = vm->compiler.comptime.in_macro_mode;
    vm->compiler.comptime.in_macro_mode         = true;
    vm->compiler.locals                = NULL;
    vm->compiler.globals               = NULL;
    vm->compiler.num_call_patches      = 0;
    vm->compiler.num_func_addr_patches = 0;

    *mark                              = (CcCodeMark){0};
    cc_code_mark_begin(vm, mark);
    int fns = 0;
    for (Obj *fn = prog; fn; fn = fn->next) {
        if (fn->is_function && obj_fn(fn)->body) {
            gen_function(vm, fn);
            fns++;
        }
    }
    cc_asm_passthru_flush(vm);
    cc_free_local_sets(vm, prog);
    patch_macro_call_addresses(vm, prog);
    for (int i = 0; i < nslots; i++)
        if (*slots[i].slot == slots[i].old_value)
            *slots[i].slot = cc_pc_to_byte_offset((Pc)obj_fn(slots[i].target)->code_addr) +
                             slots[i].addend;
    cc_code_mark_end(vm, mark, fns, 0);
    // Nothing outside the comptime program holds an address into this code,
    // and the pointer slots above were moved with it.
    mark->confined                     = true;

    vm->compiler.comptime.in_macro_mode         = saved_in_macro_mode;
    vm->compiler.locals                = saved_locals;
    vm->compiler.current_fn            = saved_current_fn;
    vm->compiler.globals               = saved_globals;
    vm->compiler.num_call_patches      = saved_num_call_patches;
    vm->compiler.num_func_addr_patches = saved_num_func_addr_patches;
    return fns;
}

static void session_comptime_ready(VirtualMachine *vm) {
    CcCodeMark *mark = &cc_tooling(vm)->session_comptime_mark;
    if (!mark->started && cc_tooling(vm)->macro_prog &&
        vm->compiler.comptime.macro_code_stale)
        regen_macro_program(vm, mark);
    vm->compiler.comptime.comptime_on_live_stack = true;
}

static void session_comptime_drop(VirtualMachine *vm) {
    cc_code_discard(vm, &cc_tooling(vm)->session_comptime_mark);
    cc_tooling(vm)->session_comptime_mark  = (CcCodeMark){0};
    vm->compiler.comptime.comptime_on_live_stack = false;
}

void cc_session_comptime_begin(VirtualMachine *vm) {
    cc_tooling(vm)->session_comptime = true;
}

void cc_session_comptime_end(VirtualMachine *vm) {
    if (!cc_tooling(vm)->session_comptime)
        return;
    session_comptime_drop(vm);
    cc_tooling(vm)->session_comptime = false;
}

static void pass_scope_unlink(VirtualMachine *vm);
static void run_function_passes(VirtualMachine *vm, Obj *fn);
static void run_analysis_passes(VirtualMachine *vm, Obj **fns, int count);
static bool variable_to_pass(const Obj *var);
static void run_variable_passes(VirtualMachine *vm, Obj *var);
static void capture_added_reads(VirtualMachine *vm, Obj *fn);

// A function body this unit supplies: one of the Objs prepended since
// `old_head`, or an earlier prototype's Obj that a definition has filled in.
static bool session_new_body(const Obj *fn, bool is_new) {
    return fn->is_function && obj_fn(fn)->body && !obj_fn(fn)->reuse_of &&
           (is_new || (!obj_fn(fn)->code_addr && !fn->passes_ran));
}

// The functions to expand, listed before the passes add to the globals.
static Obj **session_new_bodies(VirtualMachine *vm, Obj *old_head, int *count) {
    Obj **list = NULL;
    for (int fill = 0; fill < 2; fill++) {
        int  n      = 0;
        bool is_new = true;
        for (Obj *o = vm->compiler.globals; o; o = o->next) {
            is_new = is_new && o != old_head;
            if (!session_new_body(o, is_new))
                continue;
            if (fill)
                list[n] = o;
            n++;
        }
        if (!fill)
            list = arena_alloc(&vm->compiler.parser_arena,
                               (size_t)(n + 1) * sizeof *list);
        *count = n;
    }
    return list;
}

// The variables this unit supplies, listed before the passes add to the globals.
static Obj **session_new_variables(VirtualMachine *vm, Obj *old_head,
                                   int *count) {
    Obj **list = NULL;
    for (int fill = 0; fill < 2; fill++) {
        int n = 0;
        bool is_new = true;
        for (Obj *o = vm->compiler.globals; o; o = o->next) {
            is_new = is_new && o != old_head;
            if (!(is_new || o->init_added) || !variable_to_pass(o))
                continue;
            if (fill)
                list[n] = o;
            n++;
        }
        if (!fill)
            list = arena_alloc(&vm->compiler.parser_arena,
                               (size_t)(n + 1) * sizeof *list);
        *count = n;
    }
    return list;
}

static bool session_needs_expansion(VirtualMachine *vm, Obj *old_head) {
    int   n;
    Obj **fns = session_new_bodies(vm, old_head, &n);
    if (n && (cc_tooling(vm)->num_passes[PASS_FUNCTION] ||
              cc_tooling(vm)->num_passes[PASS_ANALYSIS]))
        return true;
    if (cc_tooling(vm)->num_passes[PASS_VARIABLE]) {
        int num_vars;
        session_new_variables(vm, old_head, &num_vars);
        if (num_vars)
            return true;
    }
    for (int i = 0; i < n; i++)
        if (cc_find_comptime_call(vm, obj_fn(fns[i])->def_begin,
                                  obj_fn(fns[i])->def_end))
            return true;
    for (Obj *o = vm->compiler.globals; o != old_head; o = o->next)
        if (!obj_fn(o)->reuse_of && o->has_pending_macro_init)
            return true;
    return false;
}

bool cc_session_expand_macros(VirtualMachine *vm, Obj *old_head, Node **expr) {
    if (cc_tooling(vm)->no_comptime || !vm->compiler.comptime.macro_fns ||
        (!expr && !session_needs_expansion(vm, old_head)))
        return true;
    if (!cc_tooling(vm)->macro_prog) {
        error("comptime functions are not compiled in this session");
        return false;
    }

    jmp_buf            jb;
    jmp_buf           *saved_jb = vm->error_jmp_buf;
    Obj               *saved_fn     = vm->compiler.current_fn;
    Obj               *saved_locals = vm->compiler.locals;
    Scope             *saved_scope  = vm->compiler.scope;
    CcParseTransient   saved_transient = cc_parse_transient_save(vm);
    Scope             *saved_file_scope = vm->compiler.runtime_file_scope;
    int                saved_input      = vm->compiler.comptime.cur_input;
    vm->error_jmp_buf = &jb;

    if (setjmp(jb) == 0) {
        session_comptime_ready(vm);
        cc_tooling(vm)->in_macro_expansion = true;

        if (expr) {
            vm->compiler.current_fn = NULL;
            vm->compiler.locals     = saved_locals;
            *expr                   = transform_node(vm, *expr, 0, false);
            add_type(vm, *expr);
            saved_locals = vm->compiler.locals;
        }

        Obj  *new_head = vm->compiler.globals;
        int   num_fns;
        Obj **fns = session_new_bodies(vm, old_head, &num_fns);
        for (int i = 0; i < num_fns; i++) {
            Obj *fn                 = fns[i];
            vm->compiler.current_fn = fn;
            vm->compiler.locals     = obj_fn(fn)->locals;
            obj_fn_mut(vm, fn)->body                = transform_node(vm, obj_fn(fn)->body, 0, false);
            cc_resolve_body_label_refs(vm, fn);
            cc_check_expanded_function_end(vm, fn);
            obj_fn_mut(vm, fn)->locals = vm->compiler.locals;
        }
        cc_flush_deferred_unused_labels(vm);
        vm->compiler.locals     = NULL;
        vm->compiler.current_fn = NULL;
        for (Obj *var = new_head; var != old_head; var = var->next) {
            if (!var->is_function && obj_init(var)->init_expr && !obj_fn(var)->reuse_of)
                obj_init_mut(vm, var)->init_expr = transform_node(vm, obj_init(var)->init_expr, 0, false);
        }
        cc_finalize_macro_gvar_inits(vm, new_head);

        run_analysis_passes(vm, fns, num_fns);
        if (cc_tooling(vm)->num_passes[PASS_FUNCTION]) {
            for (int i = 0; i < num_fns; i++)
                run_function_passes(vm, fns[i]);
            for (int i = 0; i < num_fns; i++)
                capture_added_reads(vm, fns[i]);
            vm->compiler.locals     = NULL;
            vm->compiler.current_fn = NULL;
        }

        if (cc_tooling(vm)->num_passes[PASS_VARIABLE]) {
            int   num_vars;
            Obj **vars = session_new_variables(vm, old_head, &num_vars);
            for (int i = 0; i < num_vars; i++)
                run_variable_passes(vm, vars[i]);
        }
        fns = session_new_bodies(vm, old_head, &num_fns);
        for (int i = 0; i < num_fns; i++)
            mark_addr_escapes(obj_fn(fns[i])->body, fns[i]);

        cc_tooling(vm)->in_macro_expansion = false;
        vm->error_jmp_buf       = saved_jb;
        vm->compiler.current_fn = saved_fn;
        vm->compiler.locals     = saved_locals;
        return true;
    }

    cc_tooling(vm)->in_macro_expansion = false;
    vm->error_jmp_buf       = saved_jb;
    vm->compiler.current_fn = saved_fn;
    vm->compiler.locals     = saved_locals;
    vm->compiler.scope      = saved_scope;
    // An error inside a pass skips its pass_scope_leave.
    pass_scope_unlink(vm);
    vm->compiler.runtime_file_scope = saved_file_scope;
    vm->compiler.comptime.cur_input = saved_input;
    cc_parse_transient_restore(vm, &saved_transient);
    longjmp(*saved_jb, 1);
}

// Both queue the same declaration, or the same function or variable.
static bool same_queued(const ComptimeText *a, const ComptimeText *b) {
    if (a->kind != b->kind)
        return false;
    return a->kind == CC_QUEUED_TEXT
               ? !strcmp(pending_text(a->text), pending_text(b->text))
               : !strcmp(a->name, b->name);
}

// A REPL line queues what it wrote; a copy of a declaration already queued
// goes. A function or variable written again is read under its new macros.
static void dedupe_pending_includes(VirtualMachine *vm, int from) {
    ComptimeQueue *q   = &vm->compiler.comptime_pending_includes;
    int            out = from;
    for (int i = from; i < q->len; i++) {
        bool seen = false;
        for (int j = 0; j < out && !seen; j++)
            seen = q->data[i].kind == CC_QUEUED_TEXT &&
                   strncmp(q->data[i].text, "#undef", 6) &&
                   same_queued(&q->data[j], &q->data[i]);
        if (!seen)
            q->data[out++] = q->data[i];
    }
    q->len = out;
}

// A reload queued, from `from` on, what the files it read hold now: that takes
// the place of what was queued from them before, so their order is kept.
// Another input's copy of a replaced declaration is replaced with its own copy
// of the new text, and stays where this input only stopped including the file.
static void replace_pending(VirtualMachine *vm, int from, int input,
                            const char *path) {
    ComptimeQueue *q      = &vm->compiler.comptime_pending_includes;
    HashMap       *read   = hashmap_get(&vm->compiler.deps.tu_deps, path);
    HashMap       *had    = vm->compiler.deps.dep_replaced;
    HashMap        queued = {};
    for (int i = from; i < q->len; i++)
        hashmap_put_borrowed(&queued, q->data[i].source, (void *)1);

    int           fresh = q->len - from;
    ComptimeText *added = malloc((size_t)(fresh + 1) * sizeof *added);
    bool         *gone  = calloc((size_t)from + 1, sizeof *gone);
    bool         *own   = calloc((size_t)from + 1, sizeof *own);
    if (!added || !gone || !own)
        error("out of memory for a reload");
    if (fresh)
        memcpy(added, q->data + from, (size_t)fresh * sizeof *added);
    for (int i = 0; i < from; i++) {
        ComptimeText *e = &q->data[i];
        own[i]          = e->input == input &&
                 (!strcmp(e->source, path) || hashmap_get(&queued, e->source) ||
                  (read && hashmap_get(read, e->source)) ||
                  (had && hashmap_get(had, e->source)));
        // A function or variable no longer written is kept, as it was.
        bool again = e->kind == CC_QUEUED_TEXT;
        for (int k = 0; k < fresh && !again; k++)
            again = same_queued(&added[k], e);
        own[i]  = own[i] && again;
        gone[i] = own[i];
    }
    for (int i = 0; i < from; i++) {
        ComptimeText *e = &q->data[i];
        if (e->input == input ||
            !(hashmap_get(&queued, e->source) ||
              (read && hashmap_get(read, e->source))))
            continue;
        for (int j = 0; j < from && !gone[i]; j++)
            gone[i] = own[j] && !strcmp(q->data[j].source, e->source) &&
                      same_queued(&q->data[j], e);
    }

    // Each input's new entries go where its first removed one was.
    ComptimeText *out    = NULL;
    int           n      = 0, cap = 0;
    HashMap       placed = {};
#define PUT(entry)                                                             \
    do {                                                                       \
        if (n == cap) {                                                        \
            cap = cap ? cap * 2 : 32;                                          \
            out = realloc(out, (size_t)cap * sizeof *out);                     \
            if (!out)                                                          \
                error("out of memory for a reload");                           \
        }                                                                      \
        out[n++] = (entry);                                                    \
    } while (0)
    for (int i = 0; i < from; i++) {
        ComptimeText *e = &q->data[i];
        if (!gone[i]) {
            PUT(*e);
            continue;
        }
        const char *who =
            e->input == input
                ? "own"
                : arena_format(vm, "%d %s", e->input, e->source);
        if (hashmap_get(&placed, who))
            continue;
        hashmap_put_borrowed(&placed, who, (void *)1);
        for (int k = 0; k < fresh; k++) {
            ComptimeText t = added[k];
            if (e->input != input) {
                if (strcmp(t.source, e->source))
                    continue;
                t.input  = e->input;
                HashMap *macros = cc_comptime_macros_reread(vm, e->macros,
                                                            t.macros, t.source);
                t.outer = e->outer == e->macros
                              ? macros
                              : cc_comptime_macros_reread(vm, e->outer, t.outer,
                                                          t.source);
                t.macros = macros;
            }
            PUT(t);
        }
    }
    if (!hashmap_get(&placed, "own"))
        for (int k = 0; k < fresh; k++)
            PUT(added[k]);
#undef PUT
    free(q->data);
    q->data     = out;
    q->len      = n;
    q->capacity = cap;
    free(added);
    free(gone);
    free(own);
    hashmap_deinit_borrowed(&placed);
    hashmap_deinit_borrowed(&queued);
}

typedef struct {
    HashMap decls, tags, ends;
    bool    built;
} ComptimeIndex;

static ComptimeIndex take_comptime_index(VirtualMachine *vm) {
    ComptimeIndex ix = {vm->compiler.comptime.comptime_decl_index,
                        vm->compiler.comptime.comptime_tag_index,
                        vm->compiler.comptime.comptime_decl_ends,
                        cc_tooling(vm)->has_comptime_decl_index};
    vm->compiler.comptime.comptime_decl_index     = (HashMap){0};
    vm->compiler.comptime.comptime_tag_index      = (HashMap){0};
    vm->compiler.comptime.comptime_decl_ends      = (HashMap){0};
    cc_tooling(vm)->has_comptime_decl_index = false;
    return ix;
}

static void put_comptime_index(VirtualMachine *vm, ComptimeIndex ix) {
    hashmap_deinit(&vm->compiler.comptime.comptime_decl_index);
    hashmap_deinit(&vm->compiler.comptime.comptime_tag_index);
    hashmap_deinit_borrowed(&vm->compiler.comptime.comptime_decl_ends);
    vm->compiler.comptime.comptime_decl_index     = ix.decls;
    vm->compiler.comptime.comptime_tag_index      = ix.tags;
    vm->compiler.comptime.comptime_decl_ends      = ix.ends;
    cc_tooling(vm)->has_comptime_decl_index = ix.built;
}

typedef struct {
    VirtualMachine *vm;
    HashMap        *into;
    const char     *path; // the reloaded file
    int             input;
} IndexWalk;

static int find_input_iter(char *key, int keylen, void *val, void *data) {
    (void)key;
    (void)keylen;
    IndexWalk *w = data;
    for (ComptimeDeclName *r = val; r; r = r->next) {
        char buf[PATH_MAX];
        if (r->decl->file && realpath(r->decl->file->name, buf) &&
            !strcmp(buf, w->path)) {
            w->input = r->decl->input;
            return 1;
        }
    }
    return 0;
}

// Appends the other inputs' entries, unresolved, behind the reloaded file's.
static int carry_inputs_iter(char *key, int keylen, void *val, void *data) {
    IndexWalk        *w    = data;
    ComptimeDeclName *head = hashmap_get2(w->into, key, keylen), *tail = head;
    while (tail && tail->next)
        tail = tail->next;
    for (ComptimeDeclName *r = val; r; r = r->next) {
        if (r->decl->input == w->input)
            continue;
        ComptimeDeclName *copy =
            arena_alloc(&w->vm->compiler.parser_arena, sizeof(*copy));
        copy->decl  = arena_alloc(&w->vm->compiler.parser_arena,
                                  sizeof(*copy->decl));
        *copy->decl = *r->decl;
        copy->decl->state = CD_NEW;
        copy->kind        = r->kind;
        if (tail)
            tail->next = copy;
        else
            head = copy;
        tail = copy;
    }
    if (head)
        hashmap_put2(w->into, key, keylen, head);
    return 0;
}

// Indexes a REPL session's input, oldest unit first so the newest definition
// of a name is found first, then `tok`, the input being run or reloaded. All
// of it counts as the primary file. A session unit's input number is -2 - i,
// which no file's takes.
// (Speed: the session is indexed again on every comptime rebuild, which
// already recompiles the whole comptime program.)
static void index_session(VirtualMachine *vm, Token *tok, int tok_input) {
    int n = cc_tooling(vm)->session_input_count;
    cc_tooling(vm)->indexing_session = true;
    for (int i = 0; i < n; i++) {
        vm->compiler.comptime.cur_input = -2 - i;
        index_input(vm, cc_tooling(vm)->session_inputs[i]);
    }
    vm->compiler.comptime.cur_input = tok_input;
    index_input(vm, tok);
    cc_tooling(vm)->indexing_session        = false;
    cc_tooling(vm)->has_comptime_decl_index = true;
}

// A reload's comptime rebuild and file-scope calls name declarations as a
// build's do, so each gets an index of the reloaded tokens; the rebuild in a
// REPL session also gets the session's. Returns the live
// one, to put back, and sets cur_input to the reloaded file's input.
// (Speed: the file is indexed once for each; sharing one index would carry
// splice state from the rebuild into the calls' parse.)
static ComptimeIndex index_reloaded_file(VirtualMachine *vm, const char *path,
                                         Token *tok, bool with_session) {
    IndexWalk     w    = {.vm = vm, .path = path, .input = vm->compiler.comptime.cur_input};
    ComptimeIndex live = take_comptime_index(vm);
    if (path)
        hashmap_foreach(&live.decls, find_input_iter, &w);
    else
        w.input = -2 - cc_tooling(vm)->session_input_count;
    vm->compiler.comptime.cur_input = w.input;

    if (with_session && (!path || cc_tooling(vm)->session_input_count))
        index_session(vm, tok, w.input);
    else
        index_input(vm, tok);
    cc_tooling(vm)->has_comptime_decl_index = true;

    w.into = &vm->compiler.comptime.comptime_decl_index;
    hashmap_foreach(&live.decls, carry_inputs_iter, &w);
    w.into = &vm->compiler.comptime.comptime_tag_index;
    hashmap_foreach(&live.tags, carry_inputs_iter, &w);
    return live;
}

typedef struct {
    VirtualMachine *vm;
    const char     *path;
    int             input;
} IncluderWalk;

// The input of a root whose preprocessing read `path`.
static int find_includer_iter(char *key, int keylen, void *val, void *data) {
    IncluderWalk *w    = data;
    void         *slot = hashmap_get2(&w->vm->compiler.deps.tu_inputs, key, keylen);
    if (!slot || !hashmap_get((HashMap *)val, w->path))
        return 0;
    w->input = (int)(intptr_t)slot - 1;
    return 1;
}

int cc_reload_input(VirtualMachine *vm, const char *path, bool *root) {
    void *slot = hashmap_get(&vm->compiler.deps.tu_inputs, path);
    *root      = slot != NULL;
    if (slot)
        return (int)(intptr_t)slot - 1;
    IncluderWalk iw = {vm, path, CC_SESSION_INPUT};
    hashmap_foreach(&vm->compiler.deps.tu_deps, find_includer_iter, &iw);
    if (iw.input >= 0)
        return iw.input;
    IndexWalk w = {.vm = vm, .path = path, .input = CC_SESSION_INPUT};
    hashmap_foreach(&vm->compiler.comptime.comptime_decl_index, find_input_iter, &w);
    return w.input >= 0 ? w.input : CC_SESSION_INPUT;
}

void cc_session_add_input(VirtualMachine *vm, Token *tok) {
    int n = cc_tooling(vm)->session_input_count;
    if (n == cc_tooling(vm)->session_input_cap) {
        int     cap  = n ? n * 2 : 16;
        Token **grow = arena_alloc(&vm->compiler.parser_arena,
                                   (size_t)cap * sizeof *grow);
        if (n)
            memcpy(grow, cc_tooling(vm)->session_inputs, (size_t)n * sizeof *grow);
        cc_tooling(vm)->session_inputs    = grow;
        cc_tooling(vm)->session_input_cap = cap;
    }
    cc_tooling(vm)->session_inputs[cc_tooling(vm)->session_input_count++] = tok;
}

static void reload_note(const char *kind, const char *name, bool is_new) {
    printf("note: comptime %s '%s' %s\n", kind, name,
           is_new ? "is new" : "changed");
}

bool cc_comptime_reload(VirtualMachine *vm, MacroFn *old_fns,
                        ComptimeVar *old_vars, int old_pending,
                        CcComptimeReload *st, const char *path,
                        Token *tok) {
    bool        session = !path;
    const char *prefix  = session ? "" : "reload: ";
    // Nothing of the old program may sit under the rebuilt one.
    session_comptime_drop(vm);
    *st                = (CcComptimeReload){0};
    st->compiled_before = cc_tooling(vm)->macro_fns_compiled;
    if (session)
        dedupe_pending_includes(vm, old_pending);
    else
        replace_pending(vm, old_pending, vm->compiler.comptime.cur_input, path);
    st->hash = cc_tooling(vm)->comptime_hash;

    // A copy of what is already live is dropped; a changed one updates the
    // live entry in place, so the old state can be put back.
    int n_fn = 0, n_var = 0;
    for (MacroFn *m = old_fns; m; m = m->next)
        n_fn++;
    for (ComptimeVar *c = old_vars; c; c = c->next)
        n_var++;
    st->fn_nodes   = arena_alloc(&vm->compiler.parser_arena,
                                 (size_t)(n_fn + 1) * sizeof(MacroFn *));
    st->fn_saved   = arena_alloc(&vm->compiler.parser_arena,
                                 (size_t)(n_fn + 1) * sizeof(MacroFn));
    st->var_nodes  = arena_alloc(&vm->compiler.parser_arena,
                                 (size_t)(n_var + 1) * sizeof(ComptimeVar *));
    st->var_saved  = arena_alloc(&vm->compiler.parser_arena,
                                 (size_t)(n_var + 1) * sizeof(ComptimeVar));
    int i = 0;
    for (MacroFn *m = old_fns; m; m = m->next, i++) {
        st->fn_nodes[i] = m;
        st->fn_saved[i] = *m;
    }
    st->fn_count = n_fn;
    i            = 0;
    for (ComptimeVar *c = old_vars; c; c = c->next, i++) {
        st->var_nodes[i] = c;
        st->var_saved[i] = *c;
    }
    st->var_count   = n_var;
    st->prog        = cc_tooling(vm)->macro_prog;
    st->context_scope = vm->compiler.comptime.macro_context_scope;
    st->data_ptr    = vm->data_ptr;
    st->pending_len = old_pending;

    bool changed = false;
    for (MacroFn **link = &vm->compiler.comptime.macro_fns; *link != old_fns;) {
        MacroFn *nw  = *link;
        MacroFn *old = NULL;
        for (MacroFn *m = old_fns; m && !old; m = m->next)
            if (!strcmp(m->name, nw->name))
                old = m;
        if (old && cc_tokens_same(old->body_tokens, nw->body_tokens)) {
            *link = nw->next;
            continue;
        }
        changed = true;
        if (!session)
            reload_note("function", nw->name, !old);
        if (old) {
            old->body_tokens          = nw->body_tokens;
            old->is_macro_entry       = nw->is_macro_entry;
            old->is_void_macro        = nw->is_void_macro;
            old->is_variadic          = nw->is_variadic;
            old->is_attribute_handler = nw->is_attribute_handler;
            old->takes_struct_functions = nw->takes_struct_functions;
            old->attribute_names      = nw->attribute_names;
            old->fixed_param_count    = nw->fixed_param_count;
            *link                     = nw->next;
        } else
            link = &nw->next;
    }
    // With no earlier program (only variables so far), none has storage yet.
    for (ComptimeVar *c = old_vars; c; c = c->next)
        c->keep_value = st->prog != NULL;
    for (ComptimeVar **link = &vm->compiler.comptime.comptime_vars; *link != old_vars;) {
        ComptimeVar *nw  = *link;
        ComptimeVar *old = NULL;
        for (ComptimeVar *c = old_vars; c && !old; c = c->next)
            if (!strcmp(c->name, nw->name))
                old = c;
        if (old && cc_tokens_same(old->decl_tokens, nw->decl_tokens)) {
            *link = nw->next;
            continue;
        }
        changed = true;
        if (!session)
            reload_note("variable", nw->name, !old);
        if (old) {
            old->decl_tokens  = nw->decl_tokens;
            old->keep_value   = false;
            old->is_evaluated = false;
            old->is_struct    = false;
            old->members      = NULL;
            *link             = nw->next;
        } else
            link = &nw->next;
    }
    // A declaration, a macro or a header that only the program's text shows.
    bool check_text = !changed && !session && st->prog;
    bool new_text =
        session && vm->compiler.comptime_pending_includes.len > old_pending;
    if (!changed && !check_text && !new_text)
        return true;
    st->parse_only = session && !vm->compiler.comptime.macro_fns;

    if (cc_tooling(vm)->no_comptime) {
        cc_comptime_reload_rollback(vm, st);
        fprintf(stderr,
                "error: %scomptime code is not compiled in this session\n",
                prefix);
        return false;
    }
    if (!cc_tooling(vm)->macro_prog)
        register_reflection_ffi(vm);

    jmp_buf  jb;
    jmp_buf *saved_jb  = vm->error_jmp_buf;
    Obj     *saved_fn  = vm->compiler.current_fn;
    Obj     *saved_loc = vm->compiler.locals;
    vm->error_jmp_buf = &jb;

    // What a compile error that unwinds out of the rebuild leaves behind.
    // parse() also starts the declaration map and the comptime file scope
    // afresh.
    Scope   *saved_scope      = vm->compiler.scope;
    CcParseTransient saved_transient = cc_parse_transient_save(vm);
    Obj     *saved_globals    = vm->compiler.globals;
    int      saved_calls      = vm->compiler.num_call_patches;
    int      saved_func_addrs = vm->compiler.num_func_addr_patches;
    uint64_t saved_warnings   = vm->compiler.warnings;
    uint64_t saved_werror     = vm->compiler.warning_errors;
    HashMap  saved_macros     = hashmap_snapshot(&vm->compiler.macros);
    HashMap  saved_decls = hashmap_snapshot(&vm->compiler.global_decl_map);
    HashMap  saved_once   = vm->compiler.pragma_once;
    HashMap  saved_guards = vm->compiler.include_guards;
    Scope   *saved_file_scope = vm->compiler.comptime.macro_file_scope;
    HashMap *saved_deps       = vm->compiler.deps.dep_set;
    // On the scope the old program sat on, never the live one: that is the last
    // input's. A first build sits on the file scope.
    Scope *base =
        st->context_scope ? st->context_scope->next : vm->compiler.scope;
    vm->compiler.scope = base;
    int           saved_input = vm->compiler.comptime.cur_input;
    ComptimeIndex live_index  = {};
    bool          indexed     = tok != NULL;
    if (indexed)
        live_index = index_reloaded_file(vm, path, tok, true);
    if (setjmp(jb) == 0) {
        int errors = vm->error_count;
        if (check_text && current_comptime_hash(vm) == st->hash) {
            if (indexed)
                put_comptime_index(vm, live_index);
            vm->compiler.comptime.cur_input = saved_input;
            vm->error_jmp_buf               = saved_jb;
            vm->compiler.scope              = saved_scope;
            hashmap_deinit(&saved_macros);
            hashmap_deinit(&saved_decls);
            return true;
        }
        if (check_text)
            printf("note: comptime declarations changed\n");
        bool ok    = compile_macro_program_ex(vm, st);
        if (indexed)
            put_comptime_index(vm, live_index);
        vm->compiler.comptime.cur_input = saved_input;
        vm->error_jmp_buf  = saved_jb;
        vm->compiler.scope = saved_scope;
        hashmap_deinit(&saved_macros);
        hashmap_restore(&vm->compiler.global_decl_map, saved_decls);
        vm->compiler.comptime.macro_file_scope = saved_file_scope;
        if (ok && vm->error_count == errors) {
            // Variables alone are recorded as a rebuild is.
            if (st->parse_only && !changed) {
                vm->compiler.current_fn = saved_fn;
                vm->compiler.locals     = saved_loc;
                return true;
            }
            st->rebuilt                     = true;
            cc_tooling(vm)->macro_fns_compiled = true;
            // The rebuild gave its code back.
            vm->compiler.comptime.macro_code_stale = true;
            vm->compiler.current_fn       = saved_fn;
            vm->compiler.locals     = saved_loc;
            return true;
        }
        cc_comptime_reload_rollback(vm, st);
        if (!vm->embedded)
            fprintf(stderr, "error: %sthe comptime code does not compile\n",
                    prefix);
        else if (vm->error_count == errors)
            error_vm(vm, "the comptime code does not compile");
        return false;
    }
    if (indexed)
        put_comptime_index(vm, live_index);
    vm->compiler.comptime.cur_input = saved_input;
    for (Scope *sc = vm->compiler.scope; sc && sc != base; sc = sc->next) {
        free_scope_maps(sc);
    }
    vm->compiler.scope                 = saved_scope;
    cc_deps_abort(vm, saved_deps);
    vm->compiler.globals               = saved_globals;
    vm->compiler.locals                = saved_loc;
    vm->compiler.current_fn            = saved_fn;
    vm->compiler.num_call_patches      = saved_calls;
    vm->compiler.num_func_addr_patches = saved_func_addrs;
    vm->compiler.warnings              = saved_warnings;
    vm->compiler.warning_errors        = saved_werror;
    cc_tooling(vm)->in_macro_expansion    = false;
    if (vm->compiler.pragma_once.buckets != saved_once.buckets) {
        hashmap_deinit(&vm->compiler.pragma_once);
        vm->compiler.pragma_once = saved_once;
    }
    if (vm->compiler.include_guards.buckets != saved_guards.buckets) {
        hashmap_deinit(&vm->compiler.include_guards);
        vm->compiler.include_guards = saved_guards;
    }
    if (vm->compiler.comptime.has_macro_snapshot) {
        hashmap_deinit(&vm->compiler.comptime.macro_snapshot_backup);
        vm->compiler.comptime.has_macro_snapshot = false;
    }
    hashmap_restore(&vm->compiler.macros, saved_macros);
    hashmap_restore(&vm->compiler.global_decl_map, saved_decls);
    vm->compiler.comptime.macro_file_scope = saved_file_scope;
    cc_comptime_reload_rollback(vm, st);
    cc_parse_transient_restore(vm, &saved_transient);
    vm->error_jmp_buf = saved_jb;
    longjmp(*saved_jb, 1);
}

bool cc_comptime_is_stale(VirtualMachine *vm, const char *path) {
    CcTooling *tl   = cc_tooling(vm);
    int       *seen = hashmap_get(&tl->expanded_against, path);
    return (seen ? *seen : 0) != tl->comptime_rebuilds;
}

void cc_comptime_expanded(VirtualMachine *vm, const char *path, bool rebuilt) {
    CcTooling *tl    = cc_tooling(vm);
    tl->comptime_rebuilds += rebuilt;
    int *seen        = hashmap_get(&tl->expanded_against, path);
    if (!seen) {
        seen = arena_alloc(&vm->compiler.parser_arena, sizeof *seen);
        hashmap_put(&tl->expanded_against, path, seen);
    }
    *seen = tl->comptime_rebuilds;
}

void cc_comptime_reload_commit(CcComptimeReload *st) {
    if (st->rebuilt && st->context_scope)
        free_scope_maps(st->context_scope);
    st->fn_nodes = NULL;
}

void cc_comptime_reload_rollback(VirtualMachine *vm, CcComptimeReload *st) {
    if (!st->fn_nodes)
        return;
    // An error in the rebuild left its code above the live code.
    cc_code_discard(vm, &st->code);
    for (int i = 0; i < st->fn_count; i++)
        *st->fn_nodes[i] = st->fn_saved[i];
    for (int i = 0; i < st->var_count; i++)
        *st->var_nodes[i] = st->var_saved[i];
    if (vm->compiler.comptime.macro_context_scope &&
        vm->compiler.comptime.macro_context_scope != st->context_scope)
        free_scope_maps(vm->compiler.comptime.macro_context_scope);
    cc_tooling(vm)->macro_prog          = st->prog;
    cc_tooling(vm)->comptime_hash       = st->hash;
    vm->compiler.comptime.macro_context_scope = st->context_scope;
    // Zero-initialized statics rely on finding the storage clear.
    if (vm->data_ptr > st->data_ptr)
        memset(st->data_ptr, 0, (size_t)(vm->data_ptr - st->data_ptr));
    vm->data_ptr                     = st->data_ptr;
    cc_tooling(vm)->macro_fns_compiled  = st->compiled_before;
    vm->compiler.comptime_pending_includes.len = st->pending_len;
    vm->compiler.comptime.comptime_on_live_stack        = false;
    vm->compiler.comptime.in_macro_mode                 = false;
    if (vm->compiler.comptime.has_macro_snapshot) {
        hashmap_restore(&vm->compiler.macros,
                        vm->compiler.comptime.macro_snapshot_backup);
        vm->compiler.comptime.has_macro_snapshot = false;
    }
    st->fn_nodes = NULL;
}

static void setup_macro_call_slots(VirtualMachine *vm, long long *fixed_args,
                                   int fixed_count) {
    for (int i = fixed_count - 1; i >= 8; i--)
        *(--vm->sp) = fixed_args[i];
    for (int i = 0; i < fixed_count && i < 8; i++)
        vm->regs[REG_A0 + i] = fixed_args[i];
}

// Execute a macro function and return the generated AST node
// describes the expansion frame execute_macro_fn should push while
// this call runs. NULL (the common case, via the wrapper below) means an
// ordinary EXPANSION_MACRO_CALL frame named after pm->name.
typedef struct ExpansionFrameHint {
    ExpansionKind kind;
    char         *name;        // NULL: the function's
    char         *target_desc; // e.g. "struct Point" (attr frames only)
    Token        *target_tok;  // the decl's own token (attr frames only)
} ExpansionFrameHint;

// The arguments of one macro call, loaded once cc_run_comptime has positioned
// the stack.
typedef struct MacroRunArgs {
    MacroFn   *pm;
    long long *fixed;
    int        fixed_count;
    bool       set_varargs; // false when the caller preloaded them
    Node     **var_nodes;
    int        var_count;
} MacroRunArgs;

static void setup_macro_run(VirtualMachine *vm, void *data) {
    MacroRunArgs *a = data;
    if (a->fixed || a->fixed_count)
        setup_macro_call_slots(vm, a->fixed, a->fixed_count);
    if (!a->set_varargs)
        return;
    cc_tooling(vm)->macro_vararg_nodes = a->pm->is_variadic ? a->var_nodes : NULL;
    cc_tooling(vm)->macro_vararg_strs  = NULL;
    vm->compiler.comptime.macro_vararg_count = a->pm->is_variadic ? a->var_count : 0;
    cc_tooling(vm)->macro_vararg_string_mode = false;
}

static Node *execute_macro_fn_ex(VirtualMachine *vm, MacroFn *pm,
                                 Token *call_tok, Node *args, int arg_count,
                                 long long                *fixed_arg_values,
                                 int                       fixed_arg_count,
                                 const ExpansionFrameHint *hint) {
    if (!pm || !pm->is_compiled || !pm->compiled_fn)
        return NULL;

    if (cc_tooling(vm)->session_comptime)
        session_comptime_ready(vm);
    if (vm->compiler.comptime.macro_code_stale && !vm->compiler.comptime.comptime_on_live_stack)
        error_tok(vm, call_tok,
                  "comptime function '%s' cannot be expanded in a live "
                  "session here",
                  pm->name);

    if (pm->is_variadic && arg_count < pm->fixed_param_count)
        error_tok(vm, call_tok,
                  "macro '%s' called with %d arguments; expected at least %d",
                  pm->name, arg_count, pm->fixed_param_count);

    if (vm->debug_vm)
        printf("Executing macro function '%s' with %d args...\n", pm->name,
               arg_count);

    // Set the compiler-internal VM global that every __builtin_* in
    // reflection.c reads instead of taking a VirtualMachine* parameter.
    VirtualMachine *saved_current_vm = __builtin_current_vm;
    __builtin_current_vm             = vm;

    Token *saved_macro_call_tok     = vm->compiler.comptime.macro_call_tok;
    Node **saved_vararg_nodes       = cc_tooling(vm)->macro_vararg_nodes;
    char **saved_vararg_strs        = cc_tooling(vm)->macro_vararg_strs;
    int    saved_vararg_count       = vm->compiler.comptime.macro_vararg_count;
    bool   saved_vararg_string_mode = cc_tooling(vm)->macro_vararg_string_mode;

    // push an expansion frame and stamp macro_call_tok with a copy of
    // call_tok carrying it, so every builder-created node this macro
    // produces (reflection.c:672 defaults new nodes' tok to macro_call_tok)
    // inherits an origin that survives past this function's return. Never
    // mutate the real call_tok -- it is shared with the un-expanded source.
    ExpansionFrame *saved_expansion_stack = vm->compiler.comptime.expansion_stack;
    if (!saved_expansion_stack)
        cc_tooling(vm)->notes = NULL; // left by a call that reported nothing
    ExpansionFrame *frame =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ExpansionFrame));
    frame->kind = hint ? hint->kind : EXPANSION_MACRO_CALL;
    frame->name = hint && hint->name ? hint->name : pm->name;
    frame->call_tok              = call_tok;
    frame->target_desc           = hint ? hint->target_desc : NULL;
    frame->target_tok            = hint ? hint->target_tok : NULL;
    frame->parent                = saved_expansion_stack;
    vm->compiler.comptime.expansion_stack = frame;

    Token *stamped_call_tok      = NULL;
    if (call_tok) {
        stamped_call_tok =
            arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
        token_assign(vm, stamped_call_tok, call_tok);
        stamped_call_tok->next      = NULL;
        tok_rare_mut(vm, stamped_call_tok)->expansion = frame;
    }
    vm->compiler.comptime.macro_call_tok = stamped_call_tok;

    cccc_comptime_handle_add_nodes(vm, args);

    // Inline macro arguments are Node* pointers to the AST nodes. Global
    // generation callers preload char* fixed arguments and set string-mode
    // varargs themselves. The arrays live here because the varargs are read
    // while the macro runs.
    MacroRunArgs run_args = {.pm = pm};
    if (fixed_arg_values) {
        run_args.fixed       = fixed_arg_values;
        run_args.fixed_count = fixed_arg_count;
    } else if (args) {
        int fixed_count = pm->is_variadic ? pm->fixed_param_count : arg_count;
        run_args.fixed_count = fixed_count;
        run_args.fixed = fixed_count > 0
                             ? alloca((size_t)fixed_count * sizeof(long long))
                             : NULL;
        Node *arg = args;
        for (int i = 0; i < fixed_count; i++) {
            run_args.fixed[i] = (long long)arg;
            if (arg)
                arg = arg->next;
        }
        run_args.set_varargs = true;
        if (pm->is_variadic) {
            run_args.var_count = arg_count - pm->fixed_param_count;
            run_args.var_nodes =
                run_args.var_count > 0
                    ? alloca(run_args.var_count * sizeof(Node *))
                    : NULL;
            for (int i = 0; i < run_args.var_count; i++) {
                run_args.var_nodes[i] = arg;
                if (arg)
                    arg = arg->next;
            }
        }
    }

    CcBodyMark bodies = cc_comptime_bodies_begin();
    long long  result_word;
    bool       failed;
    int eval_rc = cc_run_comptime(vm, (Pc)obj_fn(pm->compiled_fn)->code_addr,
                                  setup_macro_run, &run_args, &result_word,
                                  &failed);

    // Mapped to its line now: cc_comptime_bodies_end below may drop the code.
    Token *fault_tok = vm->runtime_fault
                           ? cc_comptime_fault_tok(vm, stamped_call_tok)
                           : NULL;

    // Void macros do not produce a meaningful VM return value; treat them as
    // side-effect-only.
    Node *result = pm->is_void_macro ? NULL : (Node *)result_word;

    // Restore whatever was current before this macro call (normally the
    // same vm, seeded by the engine's registry_init hook for the whole
    // compile).
    __builtin_current_vm = saved_current_vm;

    vm->compiler.comptime.macro_call_tok           = saved_macro_call_tok;
    vm->compiler.comptime.expansion_stack          = saved_expansion_stack;
    cc_tooling(vm)->macro_vararg_nodes       = saved_vararg_nodes;
    cc_tooling(vm)->macro_vararg_strs        = saved_vararg_strs;
    vm->compiler.comptime.macro_vararg_count       = saved_vararg_count;
    cc_tooling(vm)->macro_vararg_string_mode = saved_vararg_string_mode;

    vm->compiler.comptime.macro_call_tok = stamped_call_tok;
    cc_comptime_bodies_end(vm, bodies,
                           !failed && eval_rc != CCCC_HOST_SIGNAL_RC &&
                               !vm->runtime_fault);
    vm->compiler.comptime.macro_call_tok = saved_macro_call_tok;

    if (failed)
        longjmp(*vm->error_jmp_buf, 1);
    if (eval_rc == CCCC_HOST_SIGNAL_RC) {
        int sig                   = vm->dbg.host_fault_signal;
        vm->dbg.host_fault_signal = 0;
        error_tok(vm, call_tok,
                  "compile-time macro execution terminated by host signal %d",
                  sig);
    }
    // A plain opcode-handler fault (e.g. RETBUF finding an unallocated pool)
    // is not CCCC_HOST_SIGNAL_RC -- it returns -1 through the normal dispatch
    // path (see cccc_vm_note_fault/VM_TRAP_OR_RETURN, src/core/vm.c). Left
    // unchecked, the comptime function silently aborts mid-run and 'result'
    // (whatever regs[REG_A0] happened to hold) gets spliced in as if the
    // macro had completed normally.
    else if (vm->runtime_fault)
        error_tok(vm, fault_tok,
                  "compile-time macro '%s' aborted (opcode '%s' faulted)",
                  pm->name, vm->runtime_fault_op ? vm->runtime_fault_op : "?");

    if (vm->debug_vm && result)
        printf("Macro function '%s' returned node of kind %d\n", pm->name,
               result->kind);

    return result;
}

// Plain macro-call wrapper (EXPANSION_MACRO_CALL frame) -- kept as the name
// every earlier call site already uses.
static Node *execute_macro_fn(VirtualMachine *vm, MacroFn *pm, Token *call_tok,
                              Node *args, int arg_count,
                              long long *fixed_arg_values,
                              int        fixed_arg_count) {
    return execute_macro_fn_ex(vm, pm, call_tok, args, arg_count,
                               fixed_arg_values, fixed_arg_count, NULL);
}

// A cursor case takes the cursor; a pattern case one `Token *` per capture,
// matched by name.
static void check_syntax_signature(VirtualMachine *vm, SyntaxReg *reg,
                                   MacroFn *pm) {
    Type                 *ty      = pm->compiled_fn->ty;
    Type                 *param   = ty->params;
    struct SyntaxPattern *pattern = reg->compiled;
    if (reg->ns) {
        if (pm->is_variadic || !param ||
            !is_reflect_ptr(param, "TokCursor") ||
            (reg->block && !is_reflect_ptr(param->next, "Token")) ||
            !is_reflect_ptr(ty->return_ty, "Token"))
            error_tok(vm, reg->def_tok,
                      "pragma handler '%s' must be declared "
                      "'Token *%s(TokCursor *)' or "
                      "'Token *%s(TokCursor *, Token *)'",
                      reg->name, pm->name, pm->name);
        return;
    }
    if (reg->reader) {
        if (pm->is_variadic || !param || !param->next || param->next->next ||
            param->kind != TY_PTR || param->base->kind != TY_CHAR ||
            !is_reflect_ptr(param->next, "Reader") ||
            !is_reflect_ptr(ty->return_ty, "Token"))
            error_tok(vm, reg->def_tok,
                      "reader '%s' must be declared "
                      "'Token *%s(const char *, Reader *)'",
                      reg->name, pm->name);
        return;
    }
    if (!pattern) {
        if (pm->is_variadic || !param || param->next ||
            !is_reflect_ptr(param, "TokCursor") ||
            !is_reflect_ptr(ty->return_ty, "Token"))
            error_tok(vm, reg->def_tok,
                      "syntax macro '%s' must be declared "
                      "'Token *%s(TokCursor *)'",
                      reg->name, pm->name);
        return;
    }

    if (pm->is_variadic || !is_reflect_ptr(ty->return_ty, "Token"))
        error_tok(vm, reg->def_tok,
                  "syntax macro '%s' must return 'Token *' and not be variadic",
                  reg->name);
    int   count = cc_syntax_capture_count(pattern);
    bool *seen  = arena_alloc(&vm->compiler.parser_arena, count + 1);
    memset(seen, 0, count + 1);
    for (; param; param = param->next) {
        Token *name = param->param_name;
        int    i    = name ? cc_syntax_capture_index(pattern, name) : -1;
        if (i < 0)
            error_tok(vm, reg->def_tok,
                      "syntax macro '%s': parameter '%.*s' names no capture",
                      reg->name, name ? name->len : 0, name ? name->loc : "");
        bool repeats = cc_syntax_capture_depth(pattern, i) > 0;
        if (!is_reflect_ptr(param, repeats ? "TokenSeq" : "Token"))
            error_tok(vm, reg->def_tok,
                      "syntax macro '%s': parameter '%.*s' must be a '%s *'%s",
                      reg->name, name->len, name->loc,
                      repeats ? "TokenSeq" : "Token",
                      repeats ? ", because the capture repeats" : "");
        seen[i] = true;
    }
    for (int i = 0; i < count; i++)
        if (!seen[i])
            error_tok(vm, reg->def_tok,
                      "syntax macro '%s': capture '$%s' has no parameter",
                      reg->name, cc_syntax_capture_name(pattern, i));
}

const char *cc_syntax_what(SyntaxReg *reg) {
    return reg->ns       ? "pragma handler"
           : reg->reader ? "reader"
                         : "syntax macro";
}

ExpansionKind cc_syntax_expansion(SyntaxReg *reg) {
    return reg->ns       ? EXPANSION_PRAGMA
           : reg->reader ? EXPANSION_READER
                         : EXPANSION_SYNTAX_MACRO;
}

MacroFn *cc_syntax_case_fn(VirtualMachine *vm, SyntaxReg *reg) {
    // The comptime program sits on the common scope, not on an input's.
    Scope *scope = vm->compiler.scope;
    if (cc_tooling(vm)->preparse_root)
        vm->compiler.scope = cc_tooling(vm)->preparse_root;
    init_vm_segments_for_macros(vm);
    compile_all_macros(vm);
    vm->compiler.scope = scope;

    MacroFn *pm = vm->compiler.comptime.macro_fns;
    while (pm && strcmp(pm->name, reg->fn_name))
        pm = pm->next;
    if (!pm || !pm->is_compiled)
        error_tok(vm, reg->def_tok, "%s '%s' failed to compile",
                  cc_syntax_what(reg), reg->name);

    check_syntax_signature(vm, reg, pm);
    return pm;
}

Token *cc_run_syntax_case(VirtualMachine *vm, MacroFn *pm, SyntaxReg *reg,
                          Token *site, long long *args, int count) {
    ExpansionFrameHint hint = {.kind       = cc_syntax_expansion(reg),
                               .name       = reg->name,
                               .target_tok = reg->def_tok};
    // A pattern with no captures still has to pass a fixed argument array.
    long long none = 0;
    return (Token *)execute_macro_fn_ex(vm, pm, site, NULL, count,
                                        count ? args : &none, count, &hint);
}

static void comptime_struct_functions(VirtualMachine *vm, MacroFn *pm,
                                      Token *name, PendingStruct *p) {
    init_vm_segments_for_macros(vm);
    compile_all_macros(vm);
    if (!pm->is_compiled)
        error_tok(vm, name, "'%s' failed to compile", pm->name);
    cccc_comptime_handle_add(vm, p->owner, CC_H_TYPE);
    Token *type = cc_struct_type_tokens(vm, p, name);
    cccc_comptime_handle_add(vm, type, CC_H_TOKEN);
    long long args[] = {(long long)p->owner, (long long)type,
                        (long long)cc_struct_function_seq(vm, p)};
    ExpansionFrameHint hint = {.kind = EXPANSION_MACRO_CALL, .name = pm->name};
    struct TokenSeq *out = (struct TokenSeq *)execute_macro_fn_ex(
        vm, pm, name, NULL, 3, args, 3, &hint);
    if (!cc_struct_function_result(vm, out, p))
        error_tok(vm, name,
                  "'%s' must return a list of two token lists: the "
                  "declarations and the bodies",
                  pm->name);
}

static void comptime_execute_attribute(VirtualMachine *vm, MacroFn *pm,
                                       Token *tok, AttrTarget *target,
                                       Node *args, int arg_count) {
    if (!vm || !pm || !target)
        return;
    if (!pm->is_attribute_handler) {
        error_tok(vm, tok, "macro '%s' is not a custom attribute handler",
                  pm->name);
        return;
    }

    init_vm_segments_for_macros(vm);
    compile_all_macros(vm);

    if (!pm->is_compiled) {
        error_tok(vm, tok, "attribute macro '%s' failed to compile", pm->name);
        return;
    }

    int total_args = arg_count + 1;
    if (!pm->is_variadic && pm->fixed_param_count != total_args)
        error_tok(vm, tok,
                  "attribute macro '%s' called with %d arguments; expected %d",
                  pm->name, total_args, pm->fixed_param_count);
    if (pm->is_variadic && total_args < pm->fixed_param_count)
        error_tok(vm, tok,
                  "attribute macro '%s' called with %d arguments; expected at "
                  "least %d",
                  pm->name, total_args, pm->fixed_param_count);

    int fixed_count = pm->is_variadic ? pm->fixed_param_count : total_args;
    long long *fixed_values =
        fixed_count > 0 ? alloca((size_t)fixed_count * sizeof(long long))
                        : NULL;
    if (fixed_count > 0)
        fixed_values[0] = (long long)target;
    cccc_comptime_handle_add(vm, target, CC_H_ATTR_TARGET);
    cccc_comptime_handle_add_nodes(vm, args);

    Node *arg = args;
    for (int i = 1; i < fixed_count; i++) {
        fixed_values[i] = (long long)arg;
        if (arg)
            arg = arg->next;
    }

    Node **saved_vararg_nodes       = cc_tooling(vm)->macro_vararg_nodes;
    char **saved_vararg_strs        = cc_tooling(vm)->macro_vararg_strs;
    int    saved_vararg_count       = vm->compiler.comptime.macro_vararg_count;
    bool   saved_vararg_string_mode = cc_tooling(vm)->macro_vararg_string_mode;

    if (pm->is_variadic) {
        int    var_count = total_args - pm->fixed_param_count;
        Node **var_nodes =
            var_count > 0 ? alloca((size_t)var_count * sizeof(Node *)) : NULL;
        for (int i = 0; i < var_count; i++) {
            var_nodes[i] = arg;
            if (arg)
                arg = arg->next;
        }
        cc_tooling(vm)->macro_vararg_nodes       = var_nodes;
        cc_tooling(vm)->macro_vararg_strs        = NULL;
        vm->compiler.comptime.macro_vararg_count       = var_count;
        cc_tooling(vm)->macro_vararg_string_mode = false;
    } else {
        cc_tooling(vm)->macro_vararg_nodes       = NULL;
        cc_tooling(vm)->macro_vararg_strs        = NULL;
        vm->compiler.comptime.macro_vararg_count       = 0;
        cc_tooling(vm)->macro_vararg_string_mode = false;
    }

    // describe the attribute-handler frame -- target_desc is e.g.
    // "struct Point", target_tok is the decl's own token (falls back to the
    // @attr token itself, use->tok, when the target has none). The
    // struct/union/enum tag comes from the underlying Type when the target
    // is ATTR_TARGET_TYPE; other target kinds print bare.
    const char *tag = "";
    if (target->kind == ATTR_TARGET_TYPE && target->ty) {
        if (target->ty->kind == TY_STRUCT)
            tag = "struct ";
        else if (target->ty->kind == TY_UNION)
            tag = "union ";
        else if (target->ty->kind == TY_ENUM)
            tag = "enum ";
    }
    char *target_desc =
        target->name ? arena_format(vm, "%s%s", tag, target->name) : NULL;
    if (target->kind == ATTR_TARGET_MEMBER && target->name) {
        const char *owner_kind =
            target->owner && target->owner->kind == TY_UNION ? "union"
                                                             : "struct";
        Token *owner_tag = target->owner ? type_tag_token(target->owner) : NULL;
        const char *owner_name =
            owner_tag ? arena_strndup(vm, owner_tag->loc, owner_tag->len)
                      : NULL;
        target_desc = owner_name
                          ? arena_format(vm, "member %s of %s %s", target->name,
                                         owner_kind, owner_name)
                          : arena_format(vm, "member %s", target->name);
    }
    Obj               *globals_before = vm->compiler.globals;
    ExpansionFrameHint hint = {
        .kind = EXPANSION_ATTR_HANDLER,
        .name = !strcmp(target->attr_ns, "cccc")
                    ? target->attr_name
                    : arena_format(vm, "%s::%s", target->attr_ns,
                                   target->attr_name),
        .target_desc = target_desc,
        .target_tok  = target->tok ? target->tok : tok,
    };
    bool saved_recording                 = cc_tooling(vm)->macro_emit_recording;
    cc_tooling(vm)->macro_emit_recording = true;
    execute_macro_fn_ex(vm, pm, tok, NULL, total_args, fixed_values, fixed_count,
                        &hint);
    cc_tooling(vm)->macro_emit_recording = saved_recording;
    for (Obj *o = vm->compiler.globals; o && o != globals_before; o = o->next)
        if (o->is_macro_generated)
            obj_fn_mut(vm, o)->attr_origin = tok;

    cc_tooling(vm)->macro_vararg_nodes       = saved_vararg_nodes;
    cc_tooling(vm)->macro_vararg_strs        = saved_vararg_strs;
    vm->compiler.comptime.macro_vararg_count       = saved_vararg_count;
    cc_tooling(vm)->macro_vararg_string_mode = saved_vararg_string_mode;
}

// Find macro function by name
static MacroFn *find_macro_fn_by_name(VirtualMachine *vm, const char *name) {
    for (MacroFn *pm = vm->compiler.comptime.macro_fns; pm; pm = pm->next) {
        if (pm->is_macro_entry && strlen(pm->name) == strlen(name) &&
            strncmp(pm->name, name, strlen(name)) == 0)
            return pm;
    }
    return NULL;
}

// A call node's macro_scope was left by the parser, so its hashmaps are empty
// and a builtin that declares a tag or typedef would allocate buckets nothing
// frees. Lookups fall back to the linked lists once the maps are dropped.
static Node *execute_in_macro_scope(VirtualMachine *vm, MacroFn *pm,
                                    Node *node) {
    // A file-scope call of the same function passes strings, so the check is
    // at the call.
    int   at;
    Type *param = non_node_param(pm, 0, &at);
    if (param) {
        Node *arg = node->args;
        for (int i = 0; arg && i < at; i++)
            arg = arg->next;
        report_non_node_param(vm, arg ? arg->tok : node->tok, pm, param, at,
                              "a comptime call in an expression");
    }
    Scope *saved     = vm->compiler.scope;
    Scope *sc        = node_misc(node)->macro_scope;
    bool   vars_cold = sc && !sc->var_map.buckets;
    bool   tags_cold = sc && !sc->tag_map.buckets;
    if (sc)
        vm->compiler.scope = sc;
    Node *result = execute_macro_fn(vm, pm, node->tok, node->args,
                                    node_misc(node)->macro_arg_count, NULL, 0);
    if (vars_cold)
        hashmap_deinit_borrowed(&sc->var_map);
    if (tags_cold)
        hashmap_deinit_borrowed(&sc->tag_map);
    vm->compiler.scope = saved;
    return result;
}

// Lisp-style single-step macro expansion (macroexpand-1).
// Expands the outermost ND_MACRO_CALL exactly once; identity for anything else.
CC_BUILTIN(__builtin_macroexpand_1, 1);
Node *__builtin_macroexpand_1(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node)
        return node;
    if (node->kind != ND_MACRO_CALL)
        return node;
    MacroFn *pm = find_macro_fn_by_name(vm, node_misc(node)->macro_name);
    if (!pm || !pm->is_compiled)
        return node;
    Node *result = execute_in_macro_scope(vm, pm, node);
    return result ? result : node;
}

// Lisp-style full macro expansion (macroexpand).
// Repeatedly expands the outermost node via macroexpand_1 until it is no
// longer an ND_MACRO_CALL (i.e. until the form is stable at the top level).
// Does not recurse into child nodes — only the top-level call is expanded.
CC_BUILTIN(__builtin_macroexpand, 1);
Node *__builtin_macroexpand(Node *node) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm || !node)
        return node;
    int   limit   = vm->compiler.comptime.macro_recursion_limit;
    int   depth   = 0;
    Node *current = node;
    while (current && current->kind == ND_MACRO_CALL) {
        if (limit > 0 && depth >= limit) {
            error_tok(vm, current->tok,
                      "macroexpand: recursion limit exceeded expanding "
                      "'%s' (depth %d, limit %d)",
                      node_misc(current)->macro_name, depth + 1, limit);
            return current;
        }
        Node *next = __builtin_macroexpand_1(current);
        if (next == current)
            break;
        current = next;
        depth++;
    }
    return current;
}

// Recursively transform macro calls in an AST node. `stmt_pos` is true only
// when `node` sits in statement-list position (reached via the ND_EXPR_STMT
// branch below, or a macro's own re-expanded result inheriting that
// context) -- it is the sole signal that determines whether a macro
// returning a statement-kind node (ND_BLOCK, ND_IF, ...) is being used
// somewhere that can actually hold one.
static Node *transform_node(VirtualMachine *vm, Node *node, int depth,
                            bool stmt_pos);

bool cc_awaits_expansion(Node *n) {
    while (n && (n->kind == ND_MEMBER || n->kind == ND_COMMA))
        n = n->kind == ND_COMMA ? n->rhs : n->lhs;
    return n && n->kind == ND_MACRO_CALL;
}

static Node *transform_node(VirtualMachine *vm, Node *node, int depth,
                            bool stmt_pos) {
    if (!node)
        return NULL;

    // Handle ND_MACRO_CALL - this is where the magic happens
    if (node->kind == ND_MACRO_CALL) {
        if (vm->debug_vm)
            printf("  Found ND_MACRO_CALL for '%s'\n",
                   node_misc(node)->macro_name);

        MacroFn *pm = find_macro_fn_by_name(vm, node_misc(node)->macro_name);
        if (!pm) {
            error_tok(vm, node->tok, "undefined macro: %s",
                      node_misc(node)->macro_name);
            return node;
        }

        if (pm->is_void_macro) {
            error_tok(vm, node->tok,
                      "void macro '%s' cannot be used as an expression; "
                      "it only emits definitions",
                      node_misc(node)->macro_name);
            return node;
        }

        // Expression-position macros must return Node* — a plain C return type
        // (int, struct, etc.) cannot be spliced into the AST.
        if (pm->compiled_fn && pm->compiled_fn->ty &&
            pm->compiled_fn->ty->return_ty &&
            pm->compiled_fn->ty->return_ty->kind != TY_PTR) {
            error_tok(
                vm, node->tok,
                "comptime function '%s' returns a non-pointer type and cannot "
                "be used in expression position; expression-position comptime "
                "functions must return Node*",
                node_misc(node)->macro_name);
            return node;
        }

        if (!pm->is_compiled) {
            if (cc_tooling(vm)->no_comptime)
                error_tok(vm, node->tok,
                          "this runs a comptime function and -fno-comptime is "
                          "set");
            error_tok(vm, node->tok, "macro '%s' failed to compile",
                      node_misc(node)->macro_name);
            return node;
        }

        int limit = vm->compiler.comptime.macro_recursion_limit;
        if (limit > 0 && depth >= limit) {
            error_tok(vm, node->tok,
                      "macro recursion limit exceeded while expanding "
                      "'%s' (depth %d, limit %d)",
                      node_misc(node)->macro_name, depth + 1, limit);
            return node;
        }

        // Execute the macro to get the replacement AST
        if (vm->debug_vm)
            printf("  Executing macro '%s'...\n", pm->name);

        Node *result = execute_in_macro_scope(vm, pm, node);

        if (vm->debug_vm)
            printf("  Macro returned %p (kind=%d)\n", (void *)result,
                   result ? result->kind : -1);

        if (!result) {
            error_tok(vm, node->tok, "macro '%s' returned NULL",
                      node_misc(node)->macro_name);
            // Return a placeholder
            Node *placeholder =
                arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
            memset(placeholder, 0, sizeof(Node));
            placeholder->kind = ND_NUM;
            placeholder->val  = 0;
            placeholder->ty   = ty_int;
            placeholder->tok  = node->tok;
            return placeholder;
        }

        // a macro returning a statement-kind node (ND_BLOCK from a
        // multi-statement Quote(), an `if`/`for`/`return`/..., -- see
        // node_is_stmt_kind()) can only be spliced where a statement is
        // valid. Statement position lifts it via the ND_EXPR_STMT branch
        // below; anywhere else (an assignment RHS, a call argument, ...) it
        // would otherwise reach codegen as a bare, unsupported expression
        // node. Catch it here with a clear diagnostic instead.
        if (!stmt_pos && node_is_stmt_kind(result)) {
            error_tok(vm, node->tok,
                      "comptime function '%s' returned a statement and "
                      "cannot be used in expression position; return an "
                      "expression node, or wrap the template in a GNU "
                      "statement expression -- Quote(\"({ ... })\")",
                      node_misc(node)->macro_name);
            Node *placeholder =
                arena_alloc(&vm->compiler.parser_arena, sizeof(Node));
            memset(placeholder, 0, sizeof(Node));
            placeholder->kind = ND_NUM;
            placeholder->val  = 0;
            placeholder->ty   = ty_int;
            placeholder->tok  = node->tok;
            return placeholder;
        }

        // Run add_type on the result to ensure types are set
        add_type(vm, result);

        // Recursively transform in case the macro result contains more
        // macro calls -- inherit stmt_pos so a macro that returns another
        // macro call keeps the position it was itself called in.
        return transform_node(vm, result, depth + 1, stmt_pos);
    }

    // For ND_EXPR_STMT: if the inner expression is replaced by a statement-kind
    // node (e.g. a macro returned ND_IF, ND_BLOCK, ND_RETURN, ...), lift the
    // statement up to replace the entire expression-statement wrapper.
    // Without this, codegen would try to gen_expr() a statement node and fail.
    //
    // When lifting, preserve the sibling chain: any statements that follow this
    // EXPR_STMT in the enclosing block must continue executing after the lifted
    // statement.  We attach them via ->next so the body traversal above picks
    // them up in subsequent loop iterations.
    if (node->kind == ND_EXPR_STMT) {
        node->lhs = transform_node(vm, node->lhs, depth, /*stmt_pos=*/true);
        if (node->lhs) {
            if (node_is_stmt_kind(node->lhs)) {
                Node *lifted = node->lhs;
                cc_claim_spliced_chain(vm, lifted);
                // Re-attach the sibling chain so statements after the macro
                // call are not dropped.  Walk to the tail of the lifted node
                // so we don't clobber a non-NULL ->next on the lifted result
                // (e.g. a macro that returned a pre-linked chain).
                if (node->next) {
                    Node *tail = lifted;
                    while (tail->next)
                        tail = tail->next;
                    tail->next = node->next;
                }
                return lifted;
            }
        }
        return node;
    }

    // Recursively transform all child nodes. None of these fields is a
    // statement-list position for a bare macro call (a macro call parsed as
    // a statement is always wrapped in ND_EXPR_STMT, handled above), so all
    // pass stmt_pos=false.
    bool unchecked = (node->kind == ND_ADDR || node->kind == ND_ASSIGN) &&
                     cc_awaits_expansion(node->lhs);
    node->lhs      = transform_node(vm, node->lhs, depth, false);
    if (unchecked) {
        add_type(vm, node->lhs);
        const char *problem = cc_lvalue_problem(node->kind, node->lhs);
        if (problem)
            error_tok(vm, node->lhs->tok, "%s", problem);
    }
    node->rhs = transform_node(vm, node->rhs, depth, false);
    node_ctl_mut(vm, node)->cond =
        transform_node(vm, node_ctl(node)->cond, depth, false);
    node_ctl_mut(vm, node)->then =
        transform_node(vm, node_ctl(node)->then, depth, false);
    node_ctl_mut(vm, node)->els =
        transform_node(vm, node_ctl(node)->els, depth, false);
    if (node->kind == ND_CAS) {
        NodeAtom *a = node_atom_mut(vm, node);
        a->cas_addr = transform_node(vm, a->cas_addr, depth, false);
        a->cas_old  = transform_node(vm, a->cas_old, depth, false);
        a->cas_new  = transform_node(vm, a->cas_new, depth, false);
    }
    node_ctl_mut(vm, node)->init =
        transform_node(vm, node_ctl(node)->init, depth, false);
    node_ctl_mut(vm, node)->inc =
        transform_node(vm, node_ctl(node)->inc, depth, false);
    // va_ap/va_last/va_src (Node.va_form's annotation trees,
    // ast.h) are independently-parsed subtrees, not aliases into this
    // node's own lhs/rhs/etc -- a macro call inside one of them needs the
    // same expansion pass as any other child field.
    node_misc_mut(vm, node)->va_ap =
        transform_node(vm, node_misc(node)->va_ap, depth, false);
    node_misc_mut(vm, node)->va_last =
        transform_node(vm, node_misc(node)->va_last, depth, false);
    node_misc_mut(vm, node)->va_src =
        transform_node(vm, node_misc(node)->va_src, depth, false);

    // For ND_BLOCK, body is a chain of statements linked via ->next. Each
    // element is itself a statement node (an ND_EXPR_STMT if it started life
    // as a bare call), never a bare ND_MACRO_CALL, so stmt_pos=false here is
    // correct -- the ND_EXPR_STMT branch above is what actually marks its
    // own lhs as stmt_pos=true.
    if (node->body) {
        node->body = transform_node(vm, node->body, depth, false);
        // Also transform sibling statements in the chain
        for (Node *stmt = node->body; stmt; stmt = stmt->next) {
            if (stmt->next) {
                stmt->next = transform_node(vm, stmt->next, depth, false);
            }
        }
    }

    // Argument lists, in expression position. A replacement takes over the
    // argument's place in the list.
    Node *prev = NULL;
    for (Node *arg = node->args, *next; arg; arg = next) {
        next      = arg->next;
        Node *out = transform_node(vm, arg, depth, false);
        if (out != arg) {
            out       = node_clone(vm, out);
            out->next = next;
            if (prev)
                prev->next = out;
            else
                node->args = out;
        }
        prev = out;
    }

    // Transform case lists for switch
    for (Node *c = node_ctl(node)->case_next; c; c = node_ctl(c)->case_next) {
        c->body = transform_node(vm, c->body, depth, false);
    }
    if (node_ctl(node)->default_case) {
        node_ctl(node)->default_case->body = transform_node(
            vm, node_ctl(node)->default_case->body, depth, false);
    }

    return cc_retype(vm, node);
}

// Initialize VM segments for macro compilation (extracted from cc_compile)
static void init_vm_segments_for_macros(VirtualMachine *vm) {
    if (vm->text_seg)
        return; // Already initialized

    // Reserve and commit all segments (base pointers will never move)
    vm_alloc_segments(vm);

    // Initialize codegen state
    vm->compiler.current_codegen_fn = NULL;
    // sp/bp/stack_base already set correctly by vm_alloc_segments

    // Initialize source map for debugger (if enabled). Mirrors the block in
    // cc_compile() (src/core/bytecode.c) -- macro/comptime compilation runs
    // before the main program's cc_compile(), so without this the first
    // emit_source_location() call during macro codegen finds
    // source_map_capacity == 0 and corrupts the heap.
    if (vm->flags & CCCC_ENABLE_DEBUGGER) {
        vm->dbg.source_map_capacity = 1024;
        vm->dbg.source_map =
            malloc(vm->dbg.source_map_capacity * sizeof(SourceMap));
        if (!vm->dbg.source_map) {
            error("could not malloc for source map");
        }
        vm->dbg.source_map_count   = 0;
        vm->dbg.last_debug_file    = NULL;
        vm->dbg.last_debug_line    = -1;
        vm->dbg.source_index       = NULL;
        vm->dbg.source_index_count = 0;
        vm->dbg.num_debug_symbols  = 0;
        cc_debug_clear_watchpoints(vm);
    }
}

// ---------------------------------------------------------------------------
// Inline macro pre-parse execution
// ---------------------------------------------------------------------------

// (buffalo tracker): the forward declaration synthesize_forward_decl_
// tokens() builds below is prepended to the *head* of every input token
// stream, ahead of the file's own declarations -- so for a struct/union
// return type or param it always has to be spelled `struct %s`/`union %s`
// (a tag forward-reference is legal C before the tag's own definition; a
// bare typedef name is not yet visible at that position, since the file's
// typedef hasn't been parsed yet). write_type_str() below spells it from the
// tag, or for `typedef struct { ... } Pair;` -- no tag at all -- from the
// typedef name. Spelling that as `struct Pair` synthesizes a reference to a tag
// that was never declared; the reparse dutifully mints a brand new,
// forever-incomplete `struct Pair` unrelated to the real (complete)
// anonymous struct, and every site typed from the generated function's
// signature -- notably a caller's ret_buffer temp -- is left incomplete.
//
// Fixed by installing "Pair" as a real tag *only in the scope lookup*
// find_tag() (parse_core.c) consults on reparse -- push_tag_scope()'s
// TagScopeNode, matched by name content (parse_core.c:410-424), not by
// Type identity -- while leaving Type.struct_tag NULL and never recording
// a TypeNameRecord for it. That is the narrowest thing that works:
// - find_tag() on the reparsed `struct Pair` reference now resolves to
//   this exact (already complete) Type object instead of minting a new
//   incomplete one;
// - the serializer's find_tag_name() (serialize_type.c) never sees this as
//   a tag (its ctx->tags come only from TypeNameRecord, via collect_
//   scope_names() -- none was pushed here), and tag_spelling_mismatch()
//   independently blocks it too (ty->struct_tag stays NULL) -- so
//   TY_STRUCT/TY_UNION spelling still falls through to the typedef alias,
//   exactly the already-working tagless path (see cellB.c/cellD.c
//   controls: an anonymous typedef with no reflection round-trips fine);
// - aggregate_typedef_is_definition() (serialize_type.c) is likewise
//   unaffected (still keyed off type_has_tag_for_owner(), which is a
//   ctx->tags/TypeNameRecord query), so serialize_struct_def still emits
//   the single combined `typedef struct { ... } Pair;` form -- exactly one
//   emitter owns this type's definition, as before.
//
// An earlier version of this fix set Type.struct_tag (mirroring reflect_
// push_tag_scope's shape, reflection.c) and pushed a TypeNameRecord too --
// that made find_tag_name_for_provenance/aggregate_typedef_is_definition
// see a real tag, so serialize_struct_def took the *tagged* arm
// (`struct Pair { ... };`) while serialize_typedef_alias, no longer
// short-circuited by aggregate_typedef_is_definition, ALSO emitted a
// standalone `typedef struct Pair Pair;` -- three disagreeing spellings of
// one Type for three emitters that each now thought they owned it.
// Deliberately not repeated here.
// The name a reparsed `struct`/`union`/`enum` spelling uses: its tag, else the
// typedef name that install_tag_alias_for_reparse() registers as a tag alias.
static Token *reparse_tag_name(Type *ty) {
    Token *tag = type_tag_token(ty);
    return tag ? tag : type_agg(ty)->typedef_name;
}

static void install_tag_alias_for_reparse(VirtualMachine *vm, Type *ty) {
    if (!vm || !ty || !vm->compiler.scope)
        return;
    while (ty->kind == TY_PTR || ty->kind == TY_ARRAY)
        ty = ty->base;
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION && ty->kind != TY_ENUM)
        return;
    Token *name = type_agg(ty)->typedef_name;
    if (type_tag_token(ty) || !name)
        return; // already tagged, or no name at all to reference by

    // style redefinition guard: if a distinct tag of this name already
    // exists in the current scope (vanishingly unlikely -- it would mean
    // the source itself declares e.g. both `struct Pair {...};` and
    // `typedef struct {...} Pair;` -- but cheap to check), leave it
    // alone; the existing bug (an incomplete synthesized tag) is a far
    // smaller problem than corrupting an unrelated tag's scope entry.
    if (find_tag_in_current_scope(vm, name))
        return;

    TagScopeNode *node =
        arena_alloc(&vm->compiler.parser_arena, sizeof(TagScopeNode));
    node->name               = name->loc;
    node->name_len           = name->len;
    node->ty                 = ty;
    node->next               = vm->compiler.scope->tags;
    vm->compiler.scope->tags = node;
    hashmap_put2_borrowed(&vm->compiler.scope->tag_map, node->name,
                          node->name_len, node);
}

// Write a C-syntax type string into buf[0..bufsize).
// Returns number of characters written (not counting the NUL).
// Handles primitives, pointer chains, struct/union/enum tags, and falls back
// to "int" for unrepresentable types. Does NOT handle function-pointer or
// array return types — those are uncommon for generated function signatures.
static int write_type_str(Type *ty, char *buf, int bufsize) {
    if (!ty || bufsize <= 1)
        return 0;

    int n = 0;

    if (ty->is_const && bufsize - n > 6)
        n += snprintf(buf + n, bufsize - n, "const ");

    switch (ty->kind) {
        case TY_VOID:
            n += snprintf(buf + n, bufsize - n, "void");
            break;
        case TY_BOOL:
            n += snprintf(buf + n, bufsize - n, "_Bool");
            break;
        case TY_CHAR:
            n += snprintf(buf + n, bufsize - n, "%schar",
                          ty->is_unsigned     ? "unsigned "
                          : ty->is_signed_char ? "signed "
                                               : "");
            break;
        case TY_SHORT:
            n += snprintf(buf + n, bufsize - n, "%sshort",
                          ty->is_unsigned ? "unsigned " : "");
            break;
        case TY_INT:
            n += snprintf(buf + n, bufsize - n, "%sint",
                          ty->is_unsigned ? "unsigned " : "");
            break;
        case TY_LONG:
            n += snprintf(buf + n, bufsize - n, "%s%s",
                          ty->is_unsigned ? "unsigned " : "",
                          ty->is_long_long ? "long long" : "long");
            break;
        case TY_FLOAT:
            n += snprintf(buf + n, bufsize - n, "float");
            break;
        case TY_DOUBLE:
            n += snprintf(buf + n, bufsize - n, "double");
            break;
        case TY_PTR:
            n += write_type_str(ty->base, buf + n, bufsize - n);
            n += snprintf(buf + n, bufsize - n, " *");
            break;
        case TY_NULLPTR_T:
            // nullptr_t has the same size/representation as a pointer.
            n += snprintf(buf + n, bufsize - n, "void *");
            break;
        case TY_STRUCT:
            if (reparse_tag_name(ty))
                n += snprintf(buf + n, bufsize - n, "struct %.*s",
                              reparse_tag_name(ty)->len,
                              reparse_tag_name(ty)->loc);
            else
                n += snprintf(buf + n, bufsize - n, "void /*anon struct*/");
            break;
        case TY_UNION:
            if (reparse_tag_name(ty))
                n += snprintf(buf + n, bufsize - n, "union %.*s",
                              reparse_tag_name(ty)->len,
                              reparse_tag_name(ty)->loc);
            else
                n += snprintf(buf + n, bufsize - n, "void /*anon union*/");
            break;
        case TY_ENUM:
            if (reparse_tag_name(ty))
                n += snprintf(buf + n, bufsize - n, "enum %.*s",
                              reparse_tag_name(ty)->len,
                              reparse_tag_name(ty)->loc);
            else
                n += snprintf(buf + n, bufsize - n, "int");
            break;
        default:
            // Fallback: emit int. Covers edge cases like TY_LDOUBLE, TY_ARRAY,
            // TY_FUNC return types, etc.
            n += snprintf(buf + n, bufsize - n, "int");
            break;
    }
    return n;
}

// Build a C prototype token stream for fn, e.g.:
//   int generated_func(void);
// Prepend these tokens to a file's token stream to give the parser a
// forward declaration without requiring the user to write one.
static Token *synthesize_forward_decl_tokens(VirtualMachine *vm, Obj *fn) {
    if (!fn || !fn->ty || fn->ty->kind != TY_FUNC)
        return NULL;

    char  buf[512];
    char *p   = buf;
    char *end = buf + sizeof(buf) - 2; // leave room for ";\n\0"

    // see install_tag_alias_for_reparse's own comment.
    install_tag_alias_for_reparse(vm, fn->ty->return_ty);
    for (Type *pt = fn->ty->params; pt; pt = pt->next)
        install_tag_alias_for_reparse(vm, pt);

    if (fn->is_static)
        p += snprintf(p, end - p, "static ");

    // Return type
    p += write_type_str(fn->ty->return_ty, p, (int)(end - p));

    // Space + function name
    p += snprintf(p, end - p, " %s(", fn->name);

    // Parameter types
    if (fn->ty->params == NULL) {
        p += snprintf(p, end - p, "void");
    } else {
        bool first = true;
        for (Type *pt = fn->ty->params; pt; pt = pt->next) {
            if (!first)
                p += snprintf(p, end - p, ", ");
            first  = false;
            p     += write_type_str(pt, p, (int)(end - p));
        }
        if (fn->ty->is_variadic)
            p += snprintf(p, end - p, ", ...");
    }

    p += snprintf(p, end - p, ");\n");

    if (vm->debug_vm)
        printf("Synthesized forward decl: %s", buf);

    // Tokenise and convert to parser tokens
    Token *toks = tokenize_string(vm, "<inline-macro-fwd>", buf);
    if (!toks)
        return NULL;
    convert_pp_tokens(vm, toks);
    return toks;
}

// Build an extern declaration token stream for a generated global variable.
// Handles arrays by walking the type chain: e.g. char[6] emits
//   extern char banner_data[6];
// rather than the incorrect  extern int banner_data;  that write_type_str's
// TY_ARRAY fallback would produce.
static Token *synthesize_global_decl_tokens(VirtualMachine *vm, Obj *var) {
    if (!var || var->is_function)
        return NULL;

    char  buf[512];
    char *p    = buf;
    char *end  = buf + sizeof(buf) - 2;

    p          += snprintf(p, end - p, var->is_static ? "static " : "extern ");

    // see synthesize_forward_decl_tokens's identical call.
    install_tag_alias_for_reparse(vm, var->ty);

    // For array types, emit base_type name[len1][len2]... syntax.
    // Walk the type chain to collect dimensions, then emit them after the name.
    if (var->ty && var->ty->kind == TY_ARRAY) {
        // Collect array dimensions
        int   dims[16];
        int   ndims = 0;
        Type *t     = var->ty;
        while (t && t->kind == TY_ARRAY && ndims < 16) {
            dims[ndims++] = t->array_len;
            t             = t->base;
        }
        // t is now the element type
        p += write_type_str(t, p, (int)(end - p));
        p += snprintf(p, end - p, " %s", var->name);
        for (int i = 0; i < ndims; i++)
            p += snprintf(p, end - p, "[%d]", dims[i]);
        p += snprintf(p, end - p, ";\n");
    } else {
        p += write_type_str(var->ty, p, (int)(end - p));
        p += snprintf(p, end - p, " %s;\n", var->name);
    }

    if (vm->debug_vm)
        printf("Synthesized global extern decl: %s", buf);

    Token *toks = tokenize_string(vm, "<inline-macro-gvar>", buf);
    if (!toks)
        return NULL;
    convert_pp_tokens(vm, toks);
    return toks;
}

static bool is_comptime_entry_call(VirtualMachine *vm, const Token *tok) {
    if (tok->kind != TK_IDENT || !tok->next || !equal(tok->next, "("))
        return false;
    for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next)
        if (m->is_macro_entry && strlen(m->name) == (size_t)tok->len &&
            !strncmp(m->name, tok->loc, (size_t)tok->len))
            return true;
    return false;
}

Token *cc_find_comptime_call(VirtualMachine *vm, Token *from, Token *to) {
    for (Token *t = from; t && t->kind != TK_EOF; t = t->next) {
        if (is_comptime_entry_call(vm, t) || cc_is_comptime_operator(vm, t))
            return t;
        if (t == to)
            break;
    }
    return NULL;
}

static void drain_object(VirtualMachine *vm, Obj *o, Token *site) {
    cc_record_emit_object(vm, o);
    obj_fn_mut(vm, o)->gen_site  = site;
    obj_fn_mut(vm, o)->gen_input = vm->compiler.comptime.cur_input;
    o->next                      = vm->compiler.comptime.macro_globals;
    vm->compiler.comptime.macro_globals   = o;
}

// Moves what has been declared since `stop` into macro_globals.
static void drain_generated(VirtualMachine *vm, Obj *stop, Token *site) {
    Obj *o = vm->compiler.globals;
    while (o && o != stop) {
        Obj *next_obj = o->next;
        drain_object(vm, o, site);
        o = next_obj;
    }
    vm->compiler.globals = stop;
}

// Drops what has been declared since `stop`, except the input's own
// declarations, which move into macro_globals as drain_generated would: the
// parse of the input completes those.
static void discard_generated(VirtualMachine *vm, Obj *stop, Token *site) {
    Obj *o = vm->compiler.globals;
    while (o && o != stop) {
        Obj *next_obj = o->next;
        if (o->is_input_splice)
            drain_object(vm, o, site);
        o = next_obj;
    }
    vm->compiler.globals = stop;
}

// Scan a single token stream for file-scope calls to non-inline macros,
// execute them, collect generated definitions, and remove the call tokens.
// Newly generated Obj definitions are drained into vm->compiler.comptime.macro_globals
// immediately after each execution using a saved-next walk, so globals is
// always restored to its pre-call state and no cycle can form.
// The function an operator attribute at `attr` (the `operator` identifier)
// belongs to: the identifier before the declaration's first `(`.
static Token *operator_attr_function(Token *attr) {
    Token *t = attr;
    while (t && t->kind != TK_EOF && !equal(t, "]"))
        t = t->next;
    while (t && equal(t, "]"))
        t = t->next;
    Token *name = NULL;
    for (; t && t->kind != TK_EOF; t = t->next) {
        if (equal(t, "(") || equal(t, ";") || equal(t, "{"))
            break;
        if (equal(t, "[") && t->next && equal(t->next, "["))
            return NULL; // a second attribute list: leave it to the parse
        if (t->kind == TK_IDENT)
            name = t;
    }
    return t && equal(t, "(") ? name : NULL;
}

// A definition applies from where it is written, so a file-scope call sees the
// operators written above it: each is spliced into the input's scope as the
// scan reaches it.
static void preregister_operator(VirtualMachine *vm, Token *attr) {
    Token *fn = operator_attr_function(attr);
    if (!fn)
        return;
    Obj *before = vm->compiler.globals;
    comptime_index_splice(vm, &vm->compiler.comptime.comptime_decl_index, fn->loc,
                          fn->len, 1u << CDK_PROTO);
    // The parse completes the function, so it has to find it in the list.
    discard_generated(vm, before, attr);
}

static void scan_and_execute_global_calls(VirtualMachine *vm,
                                          Token         **tokens_ptr) {
    Token *prev        = NULL;
    Token *tok         = *tokens_ptr;
    int    brace_depth = 0;
    int    paren_depth = 0;
    bool   in_init     = false; // true after '=' at depth 0, until ';' or '}'

    vm->compiler.emit_before_next_block = true;
    while (tok && tok->kind != TK_EOF) {
        // Track brace/paren depth
        if (equal(tok, "{"))
            brace_depth++;
        else if (equal(tok, "}")) {
            brace_depth--;
            if (brace_depth == 0)
                in_init = false;
        } else if (equal(tok, "("))
            paren_depth++;
        else if (equal(tok, ")"))
            paren_depth--;
        else if (equal(tok, ";") && brace_depth == 0)
            in_init = false;
        else if (equal(tok, "=") && brace_depth == 0 && paren_depth == 0)
            in_init = true;

        Token *after_marker = brace_depth == 0 && paren_depth == 0
                                  ? cc_emit_marker_end(tok)
                                  : NULL;
        if (after_marker) {
            vm->compiler.emit_blocks_passed++;
            if (prev)
                prev->next = after_marker;
            else
                *tokens_ptr = after_marker;
            tok = after_marker;
            continue;
        }

        if (vm->compiler.comptime.in_preparse_calls && brace_depth == 0 &&
            paren_depth == 0 && tok->kind == TK_IDENT && tok->len == 8 &&
            strncmp(tok->loc, "operator", 8) == 0 && tok->next &&
            equal(tok->next, "(") && prev && equal(prev, ":"))
            preregister_operator(vm, tok);

        // An operator bound to a comptime function applies from here too.
        if (vm->compiler.comptime.in_preparse_calls && brace_depth == 0 &&
            paren_depth == 0 && cc_is_operator_bind(tok))
            cc_parse_operator_bind(vm, tok);

        // Only match standalone file-scope calls (outside braces/parens, not in
        // initializers)
        if (brace_depth == 0 && paren_depth == 0 && !in_init &&
            tok->kind == TK_IDENT && tok->next && equal(tok->next, "(")) {
            // Check if this identifier is a macro
            MacroFn *pm = NULL;
            for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next) {
                // At a REPL prompt `f();` is an expression unless `f` returns
                // void; a loaded file or header keeps the file rules.
                if (m->is_macro_entry &&
                    (m->is_void_macro || !tok->file ||
                     strcmp(tok->file->name, CCCC_REPL_UNIT)) &&
                    strlen(m->name) == tok->len &&
                    strncmp(m->name, tok->loc, tok->len) == 0) {
                    pm = m;
                    break;
                }
            }

            if (pm) {
                // Find matching ')'
                Token *after_paren = tok->next->next;
                int    call_depth  = 1;
                while (after_paren && after_paren->kind != TK_EOF &&
                       call_depth > 0) {
                    if (equal(after_paren, "("))
                        call_depth++;
                    else if (equal(after_paren, ")")) {
                        call_depth--;
                        if (call_depth == 0)
                            break;
                    }
                    after_paren = after_paren->next;
                }

                if (after_paren && call_depth == 0) {
                    Token *after_semi = after_paren->next;
                    if (after_semi && equal(after_semi, ";")) {
                        Token *next_tok = after_semi->next;

                        // Collect comma-separated arguments as char* strings.
                        // Each argument token sequence is stringified and
                        // placed directly in VM registers (REG_A0+) so that
                        // macro parameters declared as `char *` receive the
                        // actual string data, not a Node wrapper.
                        // TK_STR tokens pass their string value directly;
                        // keywords/idents/numbers pass their spelling.
                        int max_args = 0;
                        if (tok->next->next != after_paren) {
                            max_args        = 1;
                            int count_depth = 0;
                            for (Token *t                 = tok->next->next;
                                 t && t != after_paren; t = t->next) {
                                if (equal(t, "("))
                                    count_depth++;
                                else if (equal(t, ")") && count_depth > 0)
                                    count_depth--;
                                else if (count_depth == 0 && equal(t, ","))
                                    max_args++;
                            }
                        }
                        char **arg_strs =
                            max_args > 0 ? alloca(max_args * sizeof(char *))
                                         : NULL;
                        int    arg_count = 0;
                        Token *a = tok->next->next; // first token after '('
                        while (a && a != after_paren) {
                            int    depth     = 0;
                            Token *arg_start = a;
                            Token *arg_end   = a;
                            while (a && a != after_paren) {
                                if (equal(a, "("))
                                    depth++;
                                else if (equal(a, ")"))
                                    depth--;
                                if (depth == 0 && equal(a, ",")) {
                                    a = a->next;
                                    break;
                                }
                                arg_end = a;
                                a       = a->next;
                            }
                            char *str;
                            if (arg_start == arg_end &&
                                arg_start->kind == TK_STR) {
                                str = tok_lit(arg_start)->str;
                            } else {
                                int total = 0;
                                for (Token *t                   = arg_start;
                                     t && t != arg_end->next; t = t->next)
                                    total += t->len;
                                str = arena_alloc(&vm->compiler.parser_arena,
                                                  total + 1);
                                int pos = 0;
                                for (Token *t                   = arg_start;
                                     t && t != arg_end->next; t = t->next) {
                                    memcpy(str + pos, t->loc, t->len);
                                    pos += t->len;
                                }
                                str[pos] = '\0';
                            }
                            arg_strs[arg_count++] = str;
                        }
                        cc_check_macro_arity(vm, pm, tok, arg_count);
                        // Place char* values using the VM calling convention
                        // before calling execute_macro_fn with NULL args so
                        // the arg-setup loop inside does not overwrite them.
                        int fixed_count =
                            pm->is_variadic ? pm->fixed_param_count : arg_count;
                        long long *fixed_args =
                            fixed_count > 0 ? alloca((size_t)fixed_count *
                                                     sizeof(long long))
                                            : NULL;
                        // Comptime code only reads VM memory.
                        for (int i = 0; i < fixed_count; i++) {
                            size_t n   = strlen(arg_strs[i]) + 1;
                            char  *vmc = cccc_vm_heap_malloc_comptime(vm, (long long)n);
                            if (!vmc)
                                error_tok(vm, tok,
                                          "out of memory copying macro "
                                          "argument");
                            memcpy(vmc, arg_strs[i], n);
                            fixed_args[i] = (long long)vmc;
                        }

                        if (!pm->is_compiled) {
                            error_tok(vm, tok, "macro '%.*s' failed to compile",
                                      tok->len, tok->loc);
                        }

                        // Snapshot globals before execution so we can identify
                        // the objects this call generates.
                        Obj   *globals_before = vm->compiler.globals;
                        Scope *scope_before   = vm->compiler.scope;
                        Scope *saved_scope_next =
                            scope_before ? scope_before->next : NULL;
                        if (scope_before && vm->compiler.comptime.macro_context_scope)
                            scope_before->next =
                                vm->compiler.comptime.macro_context_scope;

                        Node **saved_vararg_nodes =
                            cc_tooling(vm)->macro_vararg_nodes;
                        char **saved_vararg_strs =
                            cc_tooling(vm)->macro_vararg_strs;
                        int saved_vararg_count =
                            vm->compiler.comptime.macro_vararg_count;
                        bool saved_vararg_string_mode =
                            cc_tooling(vm)->macro_vararg_string_mode;
                        if (pm->is_variadic) {
                            cc_tooling(vm)->macro_vararg_nodes = NULL;
                            cc_tooling(vm)->macro_vararg_strs =
                                arg_strs + pm->fixed_param_count;
                            vm->compiler.comptime.macro_vararg_count =
                                arg_count - pm->fixed_param_count;
                            cc_tooling(vm)->macro_vararg_string_mode = true;
                        } else {
                            cc_tooling(vm)->macro_vararg_nodes       = NULL;
                            cc_tooling(vm)->macro_vararg_strs        = NULL;
                            vm->compiler.comptime.macro_vararg_count       = 0;
                            cc_tooling(vm)->macro_vararg_string_mode = true;
                        }

                        bool saved_emit_recording =
                            cc_tooling(vm)->macro_emit_recording;
                        cc_tooling(vm)->macro_emit_recording = true;
                        // pre-parse file-scope generation is a
                        // distinct mechanism from AST-splice macro calls
                        // (transform_node) -- tag its frame accordingly so
                        // the note chain reads "in file-scope generation
                        // by ..." rather than "in expansion of macro ...".
                        ExpansionFrameHint file_scope_hint = {
                            .kind = EXPANSION_FILE_SCOPE,
                        };
                        Node *block_result = execute_macro_fn_ex(
                            vm, pm, tok, NULL, arg_count, fixed_args,
                            fixed_count, &file_scope_hint);
                        cc_tooling(vm)->macro_emit_recording =
                            saved_emit_recording;
                        cc_tooling(vm)->macro_vararg_nodes = saved_vararg_nodes;
                        cc_tooling(vm)->macro_vararg_strs  = saved_vararg_strs;
                        vm->compiler.comptime.macro_vararg_count = saved_vararg_count;
                        cc_tooling(vm)->macro_vararg_string_mode =
                            saved_vararg_string_mode;
                        if (scope_before)
                            scope_before->next = saved_scope_next;
                        vm->compiler.scope = scope_before;

                        // if the macro returned an ND_BLOCK,
                        // splice its body tokens into the stream so they are
                        // re-parsed at global scope instead of being silently
                        // discarded. The block came from Quote("{ ... }") so
                        // the token chain is: outer-'{' -> body tokens ->
                        // outer-'}' -> EOF. We start from
                        // block_result->tok->next (the token after the outer
                        // '{') and walk forward, tracking brace depth starting
                        // at 0, stopping just before the outer '}'. Note:
                        // compound_stmt adds declarations as side effects so
                        // block->body may be NULL; use tok-level injection.
                        //
                        // The objects this call built while evaluating
                        // block_result are the declarations the re-parse
                        // produces again from source, so they are discarded
                        // rather than drained (draining both copies emits two
                        // conflicting definitions under a native build). The
                        // input's own declarations the block named are kept:
                        // the parse binds their definitions to those Objs.
                        if (block_result && block_result->kind == ND_BLOCK &&
                            block_result->tok &&
                            block_result->tok->kind != TK_EOF &&
                            !equal(block_result->tok, "}")) {
                            Token *body_first = block_result->tok;
                            Token *body_last  = NULL;
                            int    bdepth     = 0;
                            for (Token *t = body_first; t && t->kind != TK_EOF;
                                 t        = t->next) {
                                if (equal(t, "{"))
                                    bdepth++;
                                else if (equal(t, "}")) {
                                    if (bdepth == 0)
                                        break; // outer closing brace
                                    bdepth--;
                                }
                                body_last = t;
                            }
                            if (body_last) {
                                discard_generated(vm, globals_before, tok);
                                body_last->next      = next_tok;
                                if (prev)
                                    prev->next = body_first;
                                else
                                    *tokens_ptr = body_first;
                                tok = body_first;
                                continue;
                            }
                        }

                        drain_generated(vm, globals_before, tok);

                        // Remove the call tokens from the stream
                        if (prev) {
                            prev->next = next_tok;
                        } else {
                            *tokens_ptr = next_tok;
                        }
                        tok = next_tok;
                        continue;
                    }
                }
            }
        }

        prev = tok;
        tok  = tok->next;
    }
    vm->compiler.emit_before_next_block = false;
}

// The declaration a later reference to a generated definition needs, or NULL
// when it is reached by pointer only (anonymous globals, lifted blocks).
static Token *generated_decl_tokens(VirtualMachine *vm, Obj *o) {
    if (!o->is_macro_generated || o->name[0] == '.')
        return NULL;
    if (o->is_function)
        return obj_fn(o)->body ? synthesize_forward_decl_tokens(vm, o) : NULL;
    return o->is_definition ? synthesize_global_decl_tokens(vm, o) : NULL;
}

// A scope per input for what pre-parse code declares, under a common root. The
// parse of an input adopts its scope.
void cc_ensure_preparse_seeds(VirtualMachine *vm, int count) {
    if (cc_tooling(vm)->preparse_seeds)
        return;
    if (!vm->compiler.scope)
        vm->compiler.scope = new_scope(vm);
    cc_tooling(vm)->preparse_root  = vm->compiler.scope;
    cc_tooling(vm)->preparse_seeds = arena_alloc(
        &vm->compiler.parser_arena, sizeof(PreparseSeed) * (count ? count : 1));
    cc_tooling(vm)->preparse_seed_count = count;
    for (int i = 0; i < count; i++) {
        cc_tooling(vm)->preparse_seeds[i].scope       = new_scope(vm);
        cc_tooling(vm)->preparse_seeds[i].scope->next = cc_tooling(vm)->preparse_root;
    }
}

static PreparseSeed *generation_seed(VirtualMachine *vm) {
    return cc_tooling(vm)->session_seed
               ? cc_tooling(vm)->session_seed
               : &cc_tooling(vm)->preparse_seeds[vm->compiler.comptime.cur_input];
}

// Brackets one run of a syntax macro or reader, whose AST builders declare in
// the current input.
void cc_generation_begin(VirtualMachine *vm, CcGeneration *g) {
    PreparseSeed *seed = generation_seed(vm);
    *g = (CcGeneration){.globals   = vm->compiler.globals,
                        .scope     = vm->compiler.scope,
                        .recording = cc_tooling(vm)->macro_emit_recording};
    vm->compiler.scope                = seed->scope;
    vm->compiler.runtime_file_scope   = seed->scope;
    vm->compiler.comptime.in_preparse_calls    = true;
    cc_tooling(vm)->macro_emit_recording = true;
    if (vm->compiler.comptime.macro_context_scope &&
        vm->compiler.comptime.macro_context_scope != cc_tooling(vm)->preparse_root)
        seed->scope->next = vm->compiler.comptime.macro_context_scope;
}

// Returns the declarations of what the run defined, in the order it did, as a
// list without an EOF; NULL if there are none.
Token *cc_generation_end(VirtualMachine *vm, const CcGeneration *g,
                         Token *site) {
    PreparseSeed *seed = generation_seed(vm);
    seed->scope->next  = cc_tooling(vm)->preparse_root;
    // The declarations name types by what the input's scope knows them as.
    vm->compiler.scope                = seed->scope;
    vm->compiler.runtime_file_scope   = NULL;
    vm->compiler.comptime.in_preparse_calls    = false;
    cc_tooling(vm)->macro_emit_recording = g->recording;

    Token *decls = NULL;
    for (Obj *o = vm->compiler.globals; o && o != g->globals; o = o->next) {
        Token *decl = generated_decl_tokens(vm, o);
        if (!decl || decl->kind == TK_EOF)
            continue;
        Token *tail = decl;
        while (tail->next && tail->next->kind != TK_EOF)
            tail = tail->next;
        tail->next = decls; // globals is newest first
        decls      = decl;
    }
    drain_generated(vm, g->globals, site);
    vm->compiler.scope = g->scope;
    return decls;
}

static void prepend_generated_decls(VirtualMachine *vm, Obj *generated,
                                    Obj *stop, Token **input_tokens,
                                    int count) {
    // Synthesize forward declarations for every generated function and
    // extern declarations for every generated global variable (up to `stop`),
    // prepending them to the given token streams so the parser can resolve
    // references.
    for (Obj *o = generated; o && o != stop; o = o->next) {
        for (int fi = 0; fi < count; fi++) {
            if (!input_tokens[fi])
                continue;
            Token *decl = generated_decl_tokens(vm, o);
            if (!decl)
                break;
            Token *tail = decl;
            while (tail->next && tail->next->kind != TK_EOF)
                tail = tail->next;
            tail->next       = input_tokens[fi];
            input_tokens[fi] = decl;
        }
    }
}

// Runs the file-scope calls in `*tok` against the live comptime program, for a
// reload of `path`. Returns the definitions they generate; macro_globals is
// untouched. cur_input stays on the file for the parse that follows.
Obj *cc_run_file_scope_calls(VirtualMachine *vm, const char *path,
                             Token **tok) {
    if (cc_tooling(vm)->no_comptime || !vm->compiler.comptime.macro_fns)
        return NULL;
    if (!cc_tooling(vm)->macro_prog)
        error("comptime functions are not compiled in this session");

    // The calls run in a scope of their own, which stands in for the file's, so
    // names they publish stay out of the session.
    Scope *scope = vm->compiler.scope;
    Scope *temp                   = new_scope(vm);
    temp->next                    = scope;
    Obj       *saved_globals_list = vm->compiler.comptime.macro_globals;
    Node     **saved_nodes        = cc_tooling(vm)->macro_vararg_nodes;
    char     **saved_strs         = cc_tooling(vm)->macro_vararg_strs;
    int        saved_count        = vm->compiler.comptime.macro_vararg_count;
    bool       saved_string_mode  = cc_tooling(vm)->macro_vararg_string_mode;
    bool       saved_recording    = cc_tooling(vm)->macro_emit_recording;
    Obj       *saved_fn           = vm->compiler.current_fn;
    Obj       *saved_locals       = vm->compiler.locals;
    bool       saved_preparse     = vm->compiler.comptime.in_preparse_calls;
    Scope     *saved_file_scope   = vm->compiler.runtime_file_scope;
    bool       saved_redefine     = vm->compiler.allow_fn_redefinition;
    ComptimeIndex live_index      = index_reloaded_file(vm, path, *tok, false);
    // The calls are outside any function, and declare into a map of their own.
    HashMap saved_decls = hashmap_snapshot(&vm->compiler.global_decl_map);
    hashmap_deinit(&vm->compiler.global_decl_map);
    memset(&vm->compiler.global_decl_map, 0,
           sizeof(vm->compiler.global_decl_map));
    vm->compiler.current_fn = NULL;
    vm->compiler.locals     = NULL;

    jmp_buf    jb;
    jmp_buf   *saved_jb = vm->error_jmp_buf;
    CcParseTransient saved_transient = cc_parse_transient_save(vm);
    vm->error_jmp_buf   = &jb;
    if (setjmp(jb) == 0) {
        session_comptime_ready(vm);
        cc_tooling(vm)->in_macro_expansion      = true;
        vm->compiler.comptime.macro_globals           = NULL;
        vm->compiler.scope                   = temp;
        cc_tooling(vm)->reload_file_scope_calls = true;
        vm->compiler.comptime.in_preparse_calls       = true;
        vm->compiler.runtime_file_scope      = temp;
        // A definition the calls quote meets the one it is about to replace.
        vm->compiler.allow_fn_redefinition = true;
        scan_and_execute_global_calls(vm, tok);
        vm->compiler.allow_fn_redefinition = saved_redefine;
        vm->compiler.comptime.in_preparse_calls       = saved_preparse;
        vm->compiler.runtime_file_scope      = saved_file_scope;
        put_comptime_index(vm, live_index);
        cc_tooling(vm)->reload_file_scope_calls = false;
        vm->compiler.scope                   = scope;
        hashmap_deinit_borrowed(&temp->var_map);
        hashmap_deinit_borrowed(&temp->tag_map);
        Obj *generated                      = vm->compiler.comptime.macro_globals;
        vm->compiler.comptime.macro_globals          = saved_globals_list;
        cc_tooling(vm)->in_macro_expansion     = false;
        vm->compiler.current_fn             = saved_fn;
        vm->compiler.locals                 = saved_locals;
        hashmap_restore(&vm->compiler.global_decl_map, saved_decls);
        vm->error_jmp_buf = saved_jb;
        prepend_generated_decls(vm, generated, NULL, tok, 1);
        return generated;
    }

    vm->compiler.scope = scope;
    hashmap_deinit_borrowed(&temp->var_map);
    hashmap_deinit_borrowed(&temp->tag_map);
    vm->compiler.comptime.macro_globals            = saved_globals_list;
    cc_tooling(vm)->macro_vararg_nodes       = saved_nodes;
    cc_tooling(vm)->macro_vararg_strs        = saved_strs;
    vm->compiler.comptime.macro_vararg_count       = saved_count;
    cc_tooling(vm)->macro_vararg_string_mode = saved_string_mode;
    cc_tooling(vm)->macro_emit_recording     = saved_recording;
    vm->compiler.current_fn               = saved_fn;
    vm->compiler.locals                   = saved_locals;
    hashmap_restore(&vm->compiler.global_decl_map, saved_decls);
    vm->compiler.allow_fn_redefinition    = saved_redefine;
    cc_tooling(vm)->in_macro_expansion       = false;
    cc_tooling(vm)->reload_file_scope_calls  = false;
    vm->compiler.comptime.in_preparse_calls        = saved_preparse;
    vm->compiler.runtime_file_scope       = saved_file_scope;
    put_comptime_index(vm, live_index);
    cc_parse_transient_restore(vm, &saved_transient);
    vm->error_jmp_buf = saved_jb;
    longjmp(*saved_jb, 1);
}

// Runs the expansion pass over `*tok`, a session unit or a reloaded file, as a
// build does before its parse. The handlers' AST builders declare in a scope
// over the live one. Returns what they defined, newest first, for the caller
// to add as it adds cc_run_file_scope_calls' result. Longjmps on an error.
Obj *cc_session_expand_syntax(VirtualMachine *vm, const char *path, int input,
                              Token **tok, SyntaxReg *own) {
    if (!vm->compiler.syntax_regs && !vm->compiler.pragma_regs)
        return NULL;
    Scope           *scope           = vm->compiler.scope;
    Scope           *temp            = new_scope(vm);
    PreparseSeed     seed            = {.scope = temp};
    Obj             *saved_globals   = vm->compiler.comptime.macro_globals;
    Scope           *saved_root      = cc_tooling(vm)->preparse_root;
    jmp_buf          jb;
    jmp_buf         *saved_jb        = vm->error_jmp_buf;
    CcParseTransient saved_transient = cc_parse_transient_save(vm);
    ComptimeIndex    live_index = index_reloaded_file(vm, path, *tok, false);
    temp->next                  = scope;
    vm->compiler.comptime.cur_input      = input;
    vm->compiler.comptime.macro_globals  = NULL;
    cc_tooling(vm)->preparse_root  = scope;
    cc_tooling(vm)->session_seed   = &seed;
    vm->error_jmp_buf           = &jb;
    bool failed                 = false;
    if (setjmp(jb) == 0) {
        session_comptime_ready(vm);
        cc_expand_syntax_session(vm, input, tok, own);
    } else {
        failed = true;
    }
    Obj *generated              = vm->compiler.comptime.macro_globals;
    vm->error_jmp_buf           = saved_jb;
    cc_tooling(vm)->session_seed   = NULL;
    cc_tooling(vm)->preparse_root  = saved_root;
    vm->compiler.comptime.macro_globals  = saved_globals;
    vm->compiler.scope          = scope;
    vm->compiler.comptime.cur_input      = input;
    put_comptime_index(vm, live_index);
    hashmap_deinit_borrowed(&temp->var_map);
    hashmap_deinit_borrowed(&temp->tag_map);
    if (failed) {
        cc_parse_transient_restore(vm, &saved_transient);
        longjmp(*saved_jb, 1);
    }
    return generated;
}

PreparseSeed *cc_preparse_seed(VirtualMachine *vm, int fi) {
    return cc_tooling(vm)->preparse_seeds ? &cc_tooling(vm)->preparse_seeds[fi]
                                       : NULL;
}

// Execute file-scope calls to non-inline macros before the main parse.
// For each file-scope call:
//   1. Scan the preprocessed token stream for zero-arg calls to non-inline
//      macros at file scope (brace depth 0, paren depth 0).
//   2. Execute the macro (it calls __builtin_ast_function etc.).
//   3. Drain newly-added Objs into vm->compiler.comptime.macro_globals immediately
//      (safe saved-next walk; globals is restored to its pre-call state).
//   4. Remove the call tokens so the parser never sees them.
//   5. Synthesize forward-declaration token streams for each generated
//      function/global and prepend them to every input_tokens[i].
//
// After this runs, vm->compiler.comptime.macro_globals contains the generated
// definitions. main.c appends them to the merged program before codegen.
void cc_execute_inline_macros(VirtualMachine *vm, Token **input_tokens,
                              int count) {
    if (!vm)
        return;

    if (!cc_tooling(vm)->no_comptime)
        check_comptime_decls_defined(vm);

    if (vm->compiler.syntax_regs || vm->compiler.pragma_regs) {
        // Syntax macros compile on first use, against the demand index.
        cc_comptime_index_build(vm, input_tokens, count);
        cc_ensure_preparse_seeds(vm, count);
        cc_expand_syntax_macros(vm, input_tokens, count);
    }

    if (!vm->compiler.comptime.macro_fns) {
        for (int fi = 0; fi < count; fi++)
            if (input_tokens[fi])
                scan_and_execute_global_calls(vm, &input_tokens[fi]);
        return;
    }

    // build the demand-driven declaration index. Nothing is forwarded
    // to the comptime program up front any more (that was the eager
    // build_macro_context_tokens snapshot, removed) -- declarations resolve
    // lazily, on a lookup miss, via is_typename/find_tag/primary()'s hooks
    // in src/parse.c (splice_comptime_decl et al).
    cc_comptime_index_build(vm, input_tokens, count);

    // Quick check: are there any file-scope macro calls in the token streams?
    // If not, skip init+compile here — they will happen lazily in
    // cc_expand_macros after parsing, when all symbols are defined. This avoids
    // premature ^^symbol lookups in macros that are only called in expression
    // position.
    bool any_file_scope_call = false;
    for (int fi = 0; fi < count && !any_file_scope_call; fi++) {
        Token *t  = input_tokens[fi];
        int    bd = 0, pd = 0;
        bool   in_init = false;
        while (t && t->kind != TK_EOF) {
            if (equal(t, "{"))
                bd++;
            else if (equal(t, "}")) {
                bd--;
                if (bd == 0)
                    in_init = false;
            } else if (equal(t, "("))
                pd++;
            else if (equal(t, ")"))
                pd--;
            else if (equal(t, ";") && bd == 0)
                in_init = false;
            else if (equal(t, "=") && bd == 0 && pd == 0)
                in_init = true;
            if (bd == 0 && pd == 0 && !in_init && t->kind == TK_IDENT &&
                t->next && equal(t->next, "(")) {
                for (MacroFn *m = vm->compiler.comptime.macro_fns; m; m = m->next) {
                    if (m->is_macro_entry && strlen(m->name) == t->len &&
                        strncmp(m->name, t->loc, t->len) == 0) {
                        // Check for ';' after matching ')'
                        Token *ap = t->next->next;
                        int    cd = 1;
                        while (ap && ap->kind != TK_EOF && cd > 0) {
                            if (equal(ap, "("))
                                cd++;
                            else if (equal(ap, ")")) {
                                cd--;
                                if (cd == 0)
                                    break;
                            }
                            ap = ap->next;
                        }
                        if (ap && cd == 0 && ap->next && equal(ap->next, ";"))
                            any_file_scope_call = true;
                        break;
                    }
                }
            }
            if (any_file_scope_call)
                break;
            t = t->next;
        }
    }

    if (!any_file_scope_call) {
        // No file-scope calls: just take the emit markers but defer
        // macro compilation to cc_expand_macros (after parsing).
        for (int fi = 0; fi < count; fi++)
            if (input_tokens[fi])
                scan_and_execute_global_calls(vm, &input_tokens[fi]);
        return;
    }

    if (vm->debug_vm)
        printf("Pre-parse: executing global macro calls...\n");

    // Segments must be initialised before macro bytecode can run.
    init_vm_segments_for_macros(vm);

    // Compile all macros (idempotent — subsequent call from
    // cc_expand_macros is a no-op).
    compile_all_macros(vm);

    // Ensure a top-level scope exists so that macros can register typedefs,
    // enums, and struct tags that later parser code needs to resolve.
    if (!vm->compiler.scope) {
        vm->compiler.scope = new_scope(vm);
    }

    // Scan every input token stream for file-scope calls.
    // scan_and_execute_global_calls drains generated objects into
    // macro_globals directly and restores globals after each call,
    // so no bulk-move is needed here.
    //
    // Each input's calls run in a scope of their own under the common root,
    // so the types, instances and functions one input's calls declare stay out
    // of the others. The parse of that input adopts the scope.
    cc_ensure_preparse_seeds(vm, count);
    Scope *root                    = cc_tooling(vm)->preparse_root;
    vm->compiler.comptime.in_preparse_calls = true;
    for (int fi = 0; fi < count; fi++) {
        if (!input_tokens[fi])
            continue;
        PreparseSeed *seed = &cc_tooling(vm)->preparse_seeds[fi];
        vm->compiler.scope              = seed->scope;
        vm->compiler.runtime_file_scope = seed->scope;
        vm->compiler.comptime.cur_input          = fi;
        Obj *generated_before           = vm->compiler.comptime.macro_globals;
        scan_and_execute_global_calls(vm, &input_tokens[fi]);
        prepend_generated_decls(vm, vm->compiler.comptime.macro_globals,
                                generated_before, &input_tokens[fi], 1);
    }
    vm->compiler.comptime.in_preparse_calls  = false;
    vm->compiler.runtime_file_scope = NULL;
    vm->compiler.scope              = root;

    if (vm->debug_vm)
        printf("Pre-parse global macro execution complete.\n");
}

// Expand a single ND_MACRO_CALL node using the already-compiled macros.
// Called from cc_finalize_macro_gvar_inits while in_macro_expansion is true,
// after compile_all_macros has run. Returns the expanded node (or the original
// node unchanged if it is not an ND_MACRO_CALL).
static Node *comptime_eager_expand(VirtualMachine *vm, Node *node) {
    if (!node)
        return NULL;
    // transform_node handles all ND_MACRO_CALL expansion, type annotation,
    // void/return-type checks, NULL-result errors, and recursive re-expansion.
    // Deferred global initializers are always expression position.
    return transform_node(vm, node, 0, false);
}

// Compiling the macro program runs a nested parse() and codegen; keeps the
// host function's parse state out of it and intact afterwards.
static void compile_macros_keeping_parse_state(VirtualMachine *vm) {
    init_vm_segments_for_macros(vm);
    Obj              *saved_fn       = vm->compiler.current_fn;
    Obj              *saved_locals   = vm->compiler.locals;
    Node             *saved_gotos    = vm->compiler.gotos;
    Node             *saved_labels   = vm->compiler.labels;
    Node             *saved_switch   = vm->compiler.current_switch;
    char             *saved_brk      = vm->compiler.brk_label;
    char             *saved_cont     = vm->compiler.cont_label;
    CleanupChainNode *saved_chain    = vm->compiler.cur_cleanup_chain;
    vm->compiler.current_fn          = NULL;
    vm->compiler.locals              = NULL;
    vm->compiler.gotos               = NULL;
    vm->compiler.labels              = NULL;
    vm->compiler.current_switch      = NULL;
    vm->compiler.brk_label           = NULL;
    vm->compiler.cont_label          = NULL;
    vm->compiler.cur_cleanup_chain   = NULL;
    compile_all_macros(vm);
    vm->compiler.current_fn          = saved_fn;
    vm->compiler.locals              = saved_locals;
    vm->compiler.gotos               = saved_gotos;
    vm->compiler.labels              = saved_labels;
    vm->compiler.current_switch      = saved_switch;
    vm->compiler.brk_label           = saved_brk;
    vm->compiler.cont_label          = saved_cont;
    vm->compiler.cur_cleanup_chain   = saved_chain;
}

static Node *comptime_expand_const(VirtualMachine *vm, Node *node) {
    if (!node || !cc_expr_contains_macro_call(node))
        return node;

    compile_macros_keeping_parse_state(vm);

    node                             = transform_node(vm, node, 0, false);
    add_type(vm, node);
    return node;
}

// Moves the definitions a macro created while its call was expanded (template
// instances from a Quote(), for one) from in front of `prog` onto its end, so
// codegen reaches them and the expansion walk below visits them too.
static void adopt_generated_globals(VirtualMachine *vm, Obj *prog) {
    Obj *head = vm->compiler.globals;
    if (head == prog)
        return;
    Obj *last_new = head;
    while (last_new && last_new->next != prog)
        last_new = last_new->next;
    if (!last_new)
        return;
    Obj *tail = prog;
    while (tail->next)
        tail = tail->next;
    last_new->next       = NULL;
    tail->next           = head;
    vm->compiler.globals = prog;
    serialize_forget_globals();
}

// Registers `pass`, a [[cccc::comptime]] function, to run after the unit is
// expanded.
CC_BUILTIN(__builtin_register_pass, 2);
void __builtin_register_pass(int kind, Obj *pass) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    Token *tok = cc_comptime_site_tok(vm);
    if (kind != PASS_FUNCTION && kind != PASS_UNIT && kind != PASS_VARIABLE &&
        kind != PASS_ANALYSIS)
        error_tok(vm, tok, "pass: unknown kind %d", kind);
    if (!pass || !find_macro_fn_by_name(vm, pass->name))
        error_tok(vm, tok, "pass '%s' is not a comptime function",
                  pass ? pass->name : "(null)");
    // It reads a whole program, and a session never has one.
    if (kind == PASS_UNIT && cc_tooling(vm)->repl)
        error_tok(vm, tok, "unit passes do not run in the REPL");
    // A reload registers again, with a rebuilt function if it was edited.
    if (cc_tooling(vm)->reload_file_scope_calls)
        for (int i = 0; i < cc_tooling(vm)->num_passes[kind]; i++)
            if (!strcmp(cc_tooling(vm)->passes[kind][i]->name, pass->name)) {
                cc_tooling(vm)->passes[kind][i] = pass;
                return;
            }
    for (int i = 0; i < cc_tooling(vm)->num_passes[kind]; i++)
        if (cc_tooling(vm)->passes[kind][i] == pass)
            error_tok(vm,
                      with_definition_note(
                          vm, tok, find_macro_fn_by_name(vm, pass->name)),
                      "pass '%s' is already registered", pass->name);
    if (cc_tooling(vm)->num_passes[kind] == cc_tooling(vm)->passes_cap[kind]) {
        int   cap   = cc_tooling(vm)->passes_cap[kind] * 2 + 4;
        Obj **grown = arena_alloc(&vm->compiler.parser_arena,
                                  (size_t)cap * sizeof *grown);
        if (cc_tooling(vm)->num_passes[kind])
            memcpy(grown, cc_tooling(vm)->passes[kind],
                   (size_t)cc_tooling(vm)->num_passes[kind] * sizeof *grown);
        cc_tooling(vm)->passes[kind]     = grown;
        int *inputs = arena_alloc(&vm->compiler.parser_arena,
                                  (size_t)cap * sizeof *inputs);
        if (cc_tooling(vm)->num_passes[kind])
            memcpy(inputs, cc_tooling(vm)->pass_inputs[kind],
                   (size_t)cc_tooling(vm)->num_passes[kind] * sizeof *inputs);
        cc_tooling(vm)->pass_inputs[kind] = inputs;
        cc_tooling(vm)->passes_cap[kind] = cap;
    }
    int at = cc_tooling(vm)->num_passes[kind]++;
    cc_tooling(vm)->passes[kind][at]      = pass;
    cc_tooling(vm)->pass_inputs[kind][at] = vm->compiler.comptime.cur_input;
}

static bool is_stmt_kind(NodeKind k) {
    switch (k) {
        case ND_BLOCK:
        case ND_RETURN:
        case ND_IF:
        case ND_FOR:
        case ND_DO:
        case ND_SWITCH:
        case ND_CASE:
        case ND_GOTO:
        case ND_LABEL:
        case ND_EXPR_STMT:
        case ND_ASM:
            return true;
        default:
            return false;
    }
}

static MacroFn *pass_fn(VirtualMachine *vm, Obj *pass) {
    MacroFn *pm = find_macro_fn_by_name(vm, pass->name);
    if (!pm || !pm->is_compiled)
        error_tok(vm, pass->tok, "pass '%s' failed to compile", pass->name);
    return pm;
}

void cc_pass_input_parsed(VirtualMachine *vm, int input, int count,
                          Obj *prog) {
    CcTooling *tl = cc_tooling(vm);
    if (!tl->input_scopes) {
        tl->input_scopes = arena_alloc(&vm->compiler.parser_arena,
                                       (size_t)count * sizeof *tl->input_scopes);
        tl->input_scope_count = count;
    }
    tl->input_scopes[input] = vm->compiler.scope;
    if (count == 1)
        return;
    for (Obj *o = prog; o; o = o->next)
        hashmap_put_int(&tl->obj_inputs, (long long)(intptr_t)o,
                        (void *)(intptr_t)(input + 1));
}

void cc_pass_input_new(VirtualMachine *vm, int input, const Obj *old_head) {
    CcTooling *tl = cc_tooling(vm);
    if (tl->input_scope_count < 2 || input < 0)
        return;
    for (Obj *o = vm->compiler.globals; o != old_head; o = o->next)
        hashmap_put_int(&tl->obj_inputs, (long long)(intptr_t)o,
                        (void *)(intptr_t)(input + 1));
}

int cc_obj_input(VirtualMachine *vm, const Obj *obj) {
    if (!obj)
        return -1;
    if (obj_fn(obj)->gen_site)
        return obj_fn(obj)->gen_input;
    return (int)(intptr_t)hashmap_get_int(&cc_tooling(vm)->obj_inputs,
                                          (long long)(intptr_t)obj) -
           1;
}

// What a pass displaced, to put back when it returns.
typedef struct {
    Scope *scope, *file_scope;
    int    input;
} PassScope;

// Undoes the chaining of one input's scope onto another's.
static void pass_scope_unlink(VirtualMachine *vm) {
    CcTooling *tl = cc_tooling(vm);
    if (tl->pass_link)
        tl->pass_link->next = tl->pass_linked;
    tl->pass_link = NULL;
}

static Scope *input_scope(VirtualMachine *vm, int input) {
    CcTooling *tl = cc_tooling(vm);
    return input >= 0 && input < tl->input_scope_count ? tl->input_scopes[input]
                                                       : NULL;
}

// Points name lookup, for one run of pass `i`, at the file scope of the input
// that registered it, then at that of `target`'s input, if there is a target.
static PassScope pass_scope_enter(VirtualMachine *vm, int kind, int i,
                                  const Obj *target) {
    PassScope saved = {.scope      = vm->compiler.scope,
                       .file_scope = vm->compiler.runtime_file_scope,
                       .input      = vm->compiler.comptime.cur_input};
    int    input = cc_tooling(vm)->pass_inputs[kind][i];
    Scope *own   = input_scope(vm, input);
    if (!own)
        return saved;
    int    from  = target ? cc_obj_input(vm, target) : -1;
    Scope *other = from != input ? input_scope(vm, from) : NULL;
    if (other) {
        // The two chains share their outer scopes: join before the first of
        // those, or the lookup would cycle.
        Scope *last = own;
        for (; last->next; last = last->next) {
            Scope *shared = other;
            while (shared && shared != last->next)
                shared = shared->next;
            if (shared)
                break;
        }
        cc_tooling(vm)->pass_link   = last;
        cc_tooling(vm)->pass_linked = last->next;
        last->next                  = other;
    }
    vm->compiler.scope              = own;
    vm->compiler.runtime_file_scope = own;
    vm->compiler.comptime.cur_input = input;
    return saved;
}

static void pass_scope_leave(VirtualMachine *vm, PassScope saved) {
    pass_scope_unlink(vm);
    vm->compiler.scope              = saved.scope;
    vm->compiler.runtime_file_scope = saved.file_scope;
    vm->compiler.comptime.cur_input = saved.input;
}

// Runs the analysis passes over each function, and gives up after the last if
// one reported an error.
static void run_analysis_passes(VirtualMachine *vm, Obj **fns, int count) {
    int errors = vm->error_count;
    for (int i = 0; i < cc_tooling(vm)->num_passes[PASS_ANALYSIS]; i++) {
        Obj     *pass = cc_tooling(vm)->passes[PASS_ANALYSIS][i];
        MacroFn *pm   = pass_fn(vm, pass);
        for (int k = 0; k < count; k++) {
            Obj      *fn            = fns[k];
            long long arg           = (long long)fn;
            vm->compiler.current_fn = fn;
            vm->compiler.locals     = obj_fn(fn)->locals;
            cccc_comptime_handle_add(vm, fn, CC_H_OBJ);
            vm->compiler.body_edited = false;
            Node     *body  = obj_fn(fn)->body;
            PassScope scope = pass_scope_enter(vm, PASS_ANALYSIS, i, fn);
            execute_macro_fn(vm, pm, fn->tok, NULL, 0, &arg, 1);
            pass_scope_leave(vm, scope);
            fn->passes_ran = true;
            if (vm->compiler.body_edited || obj_fn(fn)->body != body)
                error_tok(vm, fn->tok,
                          "analysis pass '%s' changed the body of '%s'",
                          pass->name, fn->name);
        }
    }
    vm->compiler.current_fn = NULL;
    vm->compiler.locals     = NULL;
    cc_stop_after_errors(vm, errors);
}

// Runs the function passes over `fn`; a pass that returns a body replaces the
// old one, so the next pass sees it.
static void run_function_passes(VirtualMachine *vm, Obj *fn) {
    vm->compiler.current_fn = fn;
    vm->compiler.locals     = obj_fn(fn)->locals;
    for (int i = 0; i < cc_tooling(vm)->num_passes[PASS_FUNCTION]; i++) {
        Obj      *pass = cc_tooling(vm)->passes[PASS_FUNCTION][i];
        MacroFn  *pm   = pass_fn(vm, pass);
        long long arg  = (long long)fn;
        cccc_comptime_handle_add(vm, fn, CC_H_OBJ);
        vm->compiler.body_edited = false;
        PassScope scope = pass_scope_enter(vm, PASS_FUNCTION, i, fn);
        Node *body = execute_macro_fn(vm, pm, fn->tok, NULL, 0, &arg, 1);
        if (!body) {
            if (vm->compiler.body_edited) {
                cc_install_function_body(vm, fn, obj_fn(fn)->body);
                mark_addr_escapes(obj_fn(fn)->body, fn);
            }
            pass_scope_leave(vm, scope);
            continue;
        }
        if (!is_stmt_kind(body->kind))
            error_tok(vm, fn->tok,
                      "pass '%s' returned an expression for '%s', not a "
                      "statement or block",
                      pass->name, fn->name);
        cc_install_function_body(vm, fn, body);
        mark_addr_escapes(obj_fn(fn)->body, fn);
        pass_scope_leave(vm, scope);
    }
    vm->compiler.body_edited   = false;
    obj_fn_mut(vm, fn)->locals = vm->compiler.locals;
    fn->passes_ran             = true;
}

// Typed passes: every function passes see has its comptime calls expanded.
// Function passes run on each function that had a body when they started;
// A variable of static storage whose initializer the variable passes have yet
// to see. String literals and the copies comptime variables leave are not the
// program's.
static bool variable_to_pass(const Obj *var) {
    return !var->is_function && !var->passes_ran && var->is_definition &&
           var->init_data && !var->is_string_literal &&
           strncmp(var->name, ".L.comptime.", 12);
}

static void run_variable_passes(VirtualMachine *vm, Obj *var) {
    for (int i = 0; i < cc_tooling(vm)->num_passes[PASS_VARIABLE]; i++) {
        MacroFn  *pm  = pass_fn(vm, cc_tooling(vm)->passes[PASS_VARIABLE][i]);
        long long arg = (long long)var;
        cccc_comptime_handle_add(vm, var, CC_H_OBJ);
        PassScope scope = pass_scope_enter(vm, PASS_VARIABLE, i, var);
        execute_macro_fn(vm, pm, var->tok, NULL, 0, &arg, 1);
        pass_scope_leave(vm, scope);
    }
    var->passes_ran = true;
    var->init_added = false;
}

// A pass can make a block body read a local of an enclosing function that the
// block did not capture when it was parsed.
typedef struct {
    VirtualMachine *vm;
    Node           *lit; // NULL outside a block literal
} CaptureWalk;

static bool enclosing_local(Obj *block, const Obj *var) {
    for (Obj *fn = obj_fn(block)->parent_fn; fn; fn = obj_fn(fn)->parent_fn) {
        for (Obj *o = obj_fn(fn)->locals; o; o = o->next)
            if (o == var)
                return true;
        for (Obj *o = obj_fn(fn)->params; o; o = o->next)
            if (o == var)
                return true;
    }
    return false;
}

static void capture_if_enclosing(CaptureWalk *walk, Obj *var) {
    if (walk->lit && var->is_local &&
        enclosing_local(node_misc(walk->lit)->block_fn, var))
        cc_block_add_capture(walk->vm, walk->lit, var);
}

// Whether `fn` is written inside `outer`, at any depth.
static bool written_in(const Obj *fn, const Obj *outer) {
    while (fn->is_nested && (fn = obj_fn(fn)->parent_fn))
        if (fn == outer)
            return true;
    return false;
}

static void add_block_captures(Node *n, void *ctx) {
    CaptureWalk *walk = ctx;
    if (n->kind == ND_VAR && n->var) {
        capture_if_enclosing(walk, n->var);
    } else if (n->kind == ND_BLOCK_LITERAL && node_misc(n)->block_fn) {
        Obj        *block = node_misc(n)->block_fn;
        CaptureWalk inner = {walk->vm, n};
        serialize_ast_walk(obj_fn(block)->body, add_block_captures, &inner);
        // Nested functions reach the enclosing locals through the block.
        for (Obj *fn = walk->vm->compiler.globals; fn; fn = fn->next)
            if (fn->is_function && obj_fn(fn)->body && written_in(fn, block))
                serialize_ast_walk(obj_fn(fn)->body, add_block_captures,
                                   &inner);
        // What an inner block captures, this one must reach too.
        for (int i = 0; i < obj_blk(block)->num_captures; i++)
            capture_if_enclosing(walk, obj_blk(block)->captures[i]);
    }
}

// A block body a pass edited may read a local it had not captured.
static void capture_added_reads(VirtualMachine *vm, Obj *fn) {
    CaptureWalk walk = {vm, NULL};
    serialize_ast_walk(obj_fn(fn)->body, add_block_captures, &walk);
}

// variable passes then run on each initialized variable, and unit passes once
// after them. Functions the passes generate are adopted into `prog` and are not
// passed over.
static void run_passes(VirtualMachine *vm, Obj *prog) {
    if (!cc_tooling(vm)->num_passes[PASS_FUNCTION] &&
        !cc_tooling(vm)->num_passes[PASS_ANALYSIS] &&
        !cc_tooling(vm)->num_passes[PASS_VARIABLE] &&
        !cc_tooling(vm)->num_passes[PASS_UNIT])
        return;
    // Before any function pass, so none sees what another rewrote.
    if (cc_tooling(vm)->num_passes[PASS_ANALYSIS]) {
        int count = 0;
        for (Obj *fn = prog; fn; fn = fn->next)
            count += fn->is_function && obj_fn(fn)->body;
        Obj **fns = arena_alloc(&vm->compiler.parser_arena,
                                (size_t)(count + 1) * sizeof *fns);
        // The list is newest first; reports read better in source order.
        int at = count;
        for (Obj *fn = prog; fn; fn = fn->next)
            if (fn->is_function && obj_fn(fn)->body)
                fns[--at] = fn;
        run_analysis_passes(vm, fns, count);
    }
    Obj *last = prog;
    while (last->next)
        last = last->next;
    for (Obj *fn = prog;; fn = fn->next) {
        if (fn->is_function && obj_fn(fn)->body)
            run_function_passes(vm, fn);
        if (fn == last)
            break;
    }
    for (Obj *fn = prog; fn; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body)
            capture_added_reads(vm, fn);
    vm->compiler.current_fn = NULL;
    vm->compiler.locals     = NULL;
    adopt_generated_globals(vm, prog);

    if (cc_tooling(vm)->num_passes[PASS_VARIABLE]) {
        last = prog;
        while (last->next)
            last = last->next;
        for (Obj *var = prog;; var = var->next) {
            if (variable_to_pass(var)) {
                run_variable_passes(vm, var);
                adopt_generated_globals(vm, prog);
            }
            if (var == last)
                break;
        }
    }

    for (int i = 0; i < cc_tooling(vm)->num_passes[PASS_UNIT]; i++) {
        Obj     *pass = cc_tooling(vm)->passes[PASS_UNIT][i];
        MacroFn *pm   = pass_fn(vm, pass);
        PassScope scope = pass_scope_enter(vm, PASS_UNIT, i, NULL);
        execute_macro_fn(vm, pm, pass->tok, NULL, 0, NULL, 0);
        pass_scope_leave(vm, scope);
        adopt_generated_globals(vm, prog);
    }
    cc_flush_deferred_unused_labels(vm);
}

// Expand all macro calls in the program
static void expand_macros(VirtualMachine *vm, Obj *prog) {
    if (!vm || !prog)
        return;

    // If no macro functions were captured, nothing to do
    if (!vm->compiler.comptime.macro_fns)
        return;

    if (vm->debug_vm)
        printf("Expanding macros in program...\n");

    // Initialize VM segments if not already done (needed for macro
    // compilation)
    init_vm_segments_for_macros(vm);

    // Enter macro expansion mode
    cc_tooling(vm)->in_macro_expansion = true;

    // First, compile all macro functions
    compile_all_macros(vm);

    // Then walk the AST and expand macro calls
    for (Obj *fn = prog; fn; fn = fn->next) {
        if (!fn->is_function || !obj_fn(fn)->body)
            continue;

        if (vm->debug_vm)
            printf("Expanding macros in function '%s'...\n", fn->name);

        // Set current function context, including the locals list so that
        // any new_lvar() calls inside __builtin_quote (e.g. pointer temps for
        // compound assignments in quote templates) are added to THIS
        // function's locals and get proper stack-offset allocation in codegen.
        vm->compiler.current_fn = fn;
        vm->compiler.locals     = obj_fn(fn)->locals;

        // Transform the function body. fn->body is the function's own
        // ND_BLOCK, not itself a bare macro call, so stmt_pos here is moot --
        // its ->body chain is walked with stmt_pos=false and the
        // ND_EXPR_STMT branch marks statement position per-element.
        obj_fn_mut(vm, fn)->body = transform_node(vm, obj_fn(fn)->body, 0, false);

        // bind any `goto host_label` / `&&host_label` a Quote template
        // spliced into this body left as a free reference.
        cc_resolve_body_label_refs(vm, fn);
        cc_check_expanded_function_end(vm, fn);

        // Flush new locals (created by quote templates) back into fn->locals.
        obj_fn_mut(vm, fn)->locals = vm->compiler.locals;
        adopt_generated_globals(vm, prog);
    }

    // every template-spliced `goto host_label` is bound now, so the
    // "unused label" warnings resolve_goto_labels() deferred can be decided.
    cc_flush_deferred_unused_labels(vm);

    // Clear locals so a stray new_lvar in a global-init comptime context
    // cannot silently attach to the last function's frame.
    vm->compiler.locals     = NULL;
    vm->compiler.current_fn = NULL;

    // Also check global initializers (constexpr init_expr expansion).
    for (Obj *var = prog; var; var = var->next) {
        if (var->is_function)
            continue;
        if (obj_init(var)->init_expr) {
            // Global initializer: always expression position.
            obj_init_mut(vm, var)->init_expr = transform_node(vm, obj_init(var)->init_expr, 0, false);
        }
    }

    // Finalize any global variable initializers whose scalar expression
    // contained an ND_MACRO_CALL at parse time (deferred by gvar_initializer).
    // Now that all macros are compiled and all symbols are defined, we can
    // safely expand and serialize those pending initializers.
    cc_finalize_macro_gvar_inits(vm, prog);

    // append every comptime variable's shadow Obj (cv->ptr_obj,
    // make_comptime_shadow_obj in compile_macro_program above) onto the end
    // of `prog` -- this is the first point after compile_macro_program runs
    // where `prog` is both known and still mutable in place (cc_compile,
    // which allocates data-segment offsets by walking `prog`, hasn't run
    // yet). Appended rather than prepended so callers holding onto `prog`'s
    // head (e.g. main.c's merged_prog) stay valid. `obj->next` doubles as
    // the "already linked" sentinel, same idiom the old
    // link_comptime_shadow_objs used -- a freshly made shadow always has
    // next == NULL (make_comptime_shadow_obj memsets it), and it is only
    // ever spliced in here, so this is unambiguous as long as
    // cc_expand_macros runs at most once per vm (true of every current
    // caller, main.c and fuzzing.c, and enforced indirectly by the
    // macro_fns-empty early return above).
    if (vm->compiler.comptime.comptime_vars) {
        Obj *tail = prog;
        while (tail->next)
            tail = tail->next;
        for (ComptimeVar *cv = vm->compiler.comptime.comptime_vars; cv; cv = cv->next) {
            Obj *obj = cv->ptr_obj;
            if (!obj || obj->next)
                continue;
            tail->next = obj;
            tail       = obj;
        }
    }

    run_passes(vm, prog);
    // An expansion or a pass can take the address of a local.
    for (Obj *fn = prog; fn; fn = fn->next)
        if (fn->is_function)
            mark_addr_escapes(obj_fn(fn)->body, fn);

    cc_tooling(vm)->in_macro_expansion = false;

    if (vm->debug_vm)
        printf("Macro expansion complete.\n");
}

typedef struct {
    VirtualMachine *vm;
    Obj            *prog;
} ExpandJob;

static void expand_job(void *p) {
    ExpandJob *j = p;
    expand_macros(j->vm, j->prog);
}

void cc_expand_macros(VirtualMachine *vm, Obj *prog) {
    ExpandJob job = {vm, prog};
    cc_on_large_stack(vm, expand_job, &job);
}

// Runs a member-call hook: `Node *hook(Node *recv, ...)` gets the receiver
// lvalue and the call's parsed arguments (VarargAt).
static Node *comptime_member_call(VirtualMachine *vm, ParseSite *site) {
    MacroFn *pm = find_macro_fn_by_name(vm, site->hook->name);
    if (!pm)
        error_tok(vm, site->tok, "member hook '%s' is not a comptime function",
                  site->hook->name);
    compile_macros_keeping_parse_state(vm);
    if (!pm->is_compiled)
        error_tok(vm, site->tok, "member hook '%s' failed to compile",
                  pm->name);
    cc_check_macro_arity(vm, pm, site->tok, site->argc + 1);

    Node *recv = site->node;
    recv->next = site->args;
    Node *result =
        execute_macro_fn(vm, pm, site->tok, recv, site->argc + 1, NULL, 0);
    if (!result)
        error_tok(vm, site->tok, "member hook '%s' returned no expression",
                  pm->name);
    return result;
}

// Registers `hook`, a [[cccc::comptime]] function, for calls `v.member(...)`
// on a struct or union `ty` that has no such member.
CC_BUILTIN(__builtin_register_member_hook, 3);
void __builtin_register_member_hook(Type *ty, const char *member, Obj *hook) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    Token *tok = cc_comptime_site_tok(vm);
    if (!ty || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        error_tok(vm, tok, "member hook: type is not a struct or union");
    if (!member || !*member)
        error_tok(vm, tok, "member hook: member name is empty");
    MacroFn *pm = hook ? find_macro_fn_by_name(vm, hook->name) : NULL;
    if (!pm)
        error_tok(vm, tok, "member hook '%s' is not a comptime function",
                  hook ? hook->name : "(null)");
    int   at;
    Type *param = pm->is_compiled ? non_node_param(pm, 0, &at) : NULL;
    if (param)
        report_non_node_param(vm, with_definition_note(vm, tok, pm), pm, param,
                              at, "a member hook call");
    if (cc_add_member_hook(vm, (MemberHook){.ty = ty, .name = member, .fn = hook}))
        error_tok(vm, with_definition_note(vm, tok, pm),
                  "member hook '%s' is already registered", member);
}

static bool same_aggregate(Type *a, Type *b) {
    while (a->origin)
        a = a->origin;
    while (b->origin)
        b = b->origin;
    return a == b;
}

// Makes `v.name(...)` on a struct or union `ty` a call of `fn`, whose first
// parameter is the receiver; with `is_static` there is none.
CC_BUILTIN(__builtin_register_method, 4);
void __builtin_register_method(Obj *fn, Type *ty, const char *name,
                               bool is_static) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    Token *tok = cc_comptime_site_tok(vm);
    if (!fn || !fn->is_function)
        error_tok(vm, tok, "a method needs a function");
    if (fn->tok)
        tok = fn->tok;
    if (fn->is_nested)
        error_tok(vm, tok, "a nested function cannot be a method");
    if (!name || !*name)
        error_tok(vm, tok, "method: the name is empty");
    if (!ty || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        error_tok(vm, tok, "method '%s': the type is not a struct or union",
                  name);
    if (!is_static) {
        Type *recv = fn->ty->params;
        if (recv && recv->kind == TY_PTR)
            recv = recv->base;
        if (!recv || !same_aggregate(recv, ty))
            error_tok(vm, tok,
                      "method '%s' must take the struct or union, or a pointer "
                      "to it, as its first parameter",
                      name);
    }
    MemberHook  method = {.ty        = ty,
                          .name      = name,
                          .fn        = fn,
                          .is_method = true,
                          .is_static = is_static};
    MemberHook *old    = cc_add_member_hook(vm, method);
    if (!old) {
        cc_check_missed_lookup(vm, ty, name, is_static, tok);
        return;
    }
    // A later declaration of the function, or its new definition in a live
    // session.
    if (!old->is_method || strcmp(old->fn->name, fn->name) ||
        old->is_static != is_static)
        error_tok(vm, with_object_note(vm, tok, old->fn),
                  "method '%s' is already defined for this type", name);
    old->fn = fn;
}

static Type *lookup_type(VirtualMachine *vm, Type *ty, const char *what) {
    if (!ty || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        error_tok(vm, cc_comptime_site_tok(vm),
                  "%s: the type is not a struct or union", what);
    return ty;
}

CC_BUILTIN(__builtin_ast_type_operator, 2);
Obj *__builtin_ast_type_operator(Type *ty, const char *symbol) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    lookup_type(vm, ty, "TypeOperator");
    if (!symbol)
        error_tok(vm, cc_comptime_site_tok(vm), "TypeOperator: no operator");
    return cc_type_operator(vm, ty, symbol, vm->compiler.comptime.macro_call_tok);
}

CC_BUILTIN(__builtin_ast_type_method, 2);
Obj *__builtin_ast_type_method(Type *ty, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    lookup_type(vm, ty, "TypeMethod");
    if (!name)
        error_tok(vm, cc_comptime_site_tok(vm), "TypeMethod: no name");
    return cc_type_method(vm, ty, name, false,
                          vm->compiler.comptime.macro_call_tok);
}

CC_BUILTIN(__builtin_ast_type_method_so_far, 2);
Obj *__builtin_ast_type_method_so_far(Type *ty, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    lookup_type(vm, ty, "TypeMethodSoFar");
    if (!name)
        error_tok(vm, cc_comptime_site_tok(vm), "TypeMethodSoFar: no name");
    return cc_type_method(vm, ty, name, false, NULL);
}

CC_BUILTIN(__builtin_ast_type_static_method, 2);
Obj *__builtin_ast_type_static_method(Type *ty, const char *name) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return NULL;
    lookup_type(vm, ty, "TypeStaticMethod");
    if (!name)
        error_tok(vm, cc_comptime_site_tok(vm), "TypeStaticMethod: no name");
    return cc_type_method(vm, ty, name, true,
                          vm->compiler.comptime.macro_call_tok);
}

// Makes `T(...)`, where T is the type `fn` returns, a call of `fn`.
CC_BUILTIN(__builtin_register_constructor, 1);
void __builtin_register_constructor(Obj *fn) {
    VirtualMachine *vm = __builtin_current_vm;
    if (!vm)
        return;
    Token *tok = cc_comptime_site_tok(vm);
    if (!fn || !fn->is_function)
        error_tok(vm, tok, "a constructor needs a function");
    if (fn->tok)
        tok = fn->tok;
    if (fn->is_nested)
        error_tok(vm, tok, "a nested function cannot be a constructor");
    Type *ty = fn->ty->return_ty;
    if (ty->kind != TY_STRUCT && ty->kind != TY_UNION)
        error_tok(vm, tok, "a constructor returns a struct or union");
    MemberHook *old = cc_find_constructor(vm, ty);
    if (!old && *cc_constructed(vm, ty))
        error_tok(vm, tok,
                  "the constructor '%s' is declared after its type was "
                  "constructed without one",
                  fn->name);
    if (!old) {
        cc_add_member_hook(
            vm, (MemberHook){.ty = ty, .name = CONSTRUCTOR_HOOK, .fn = fn});
        return;
    }
    // As for a method: a later declaration, or a live session's definition.
    if (strcmp(old->fn->name, fn->name))
        error_tok(vm, with_object_note(vm, tok, old->fn),
                  "this type already has the constructor '%s'", old->fn->name);
    old->fn = fn;
}

// The parser's comptime entry (see src/core/parse_site.c).
void cccc_comptime_parse_site(VirtualMachine *vm, ParseSite *site) {
    switch (site->kind) {
        case SITE_CONST_EXPR:
            site->node = comptime_expand_const(vm, site->node);
            break;
        case SITE_EAGER_EXPAND:
            site->node = comptime_eager_expand(vm, site->node);
            break;
        case SITE_ATTR:
            comptime_execute_attribute(vm, site->fn, site->tok, site->target,
                                       site->args, site->argc);
            break;
        case SITE_STRUCT_FNS:
            comptime_struct_functions(vm, site->fn, site->tok, site->owner);
            break;
        case SITE_RESOLVE_TYPENAME:
            site->done = comptime_resolve_typename(vm, site->tok);
            break;
        case SITE_RESOLVE_TAG:
            site->done = comptime_resolve_tag(vm, site->tok);
            break;
        case SITE_RESOLVE_VAR:
            site->done = comptime_resolve_var(vm, site->tok);
            break;
        case SITE_MEMBER_CALL:
            site->node = comptime_member_call(vm, site);
            break;
        case SITE_NOTE_SIGNATURE:
            cccc_builtin_note_signature(site->name, site->ty, site->file);
            break;
        case SITE_NOTE_HANDLE:
            cccc_comptime_handle_add(vm, site->ptr, site->handle_kind);
            break;
    }
}
