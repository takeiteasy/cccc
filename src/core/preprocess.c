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

 This file was original part of chibicc by Rui Ueyama (MIT)
 https://github.com/rui314/chibicc
*/

// This file implements the C preprocessor.
//
// The preprocessor takes a list of tokens as an input and returns a
// new list of tokens as an output.
//
// The preprocessing language is designed in such a way that that's
// guaranteed to stop even if there is a recursive macro.
// Informally speaking, a macro is applied only once for each token.
// That is, if a macro token T appears in a result of direct or
// indirect macro expansion of T, T won't be expanded any further.
// For example, if T is defined as U, and U is defined as T, then
// token T is expanded to U and then to T and the macro expansion
// stops at that point.
//
// To achieve the above behavior, we attach for each token a set of
// macro names from which the token is expanded. The set is called
// "hideset". Hideset is initially empty, and every time we expand a
// macro, the macro name is added to the resulting tokens' hidesets.
//
// The above macro expansion algorithm is explained in this document
// written by Dave Prossor, which is used as a basis for the
// standard's wording:
// https://github.com/rui314/chibicc/wiki/cpp.algo.pdf

// glibc declares nftw and the FTW_* flags only under _XOPEN_SOURCE >= 500.
#if defined(__linux__) && !defined(_XOPEN_SOURCE)
#define _DEFAULT_SOURCE 1
#define _XOPEN_SOURCE 700
#endif
#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "safety.h"
#include "./parse_internal.h"
#include <fenv.h>  // host <fenv.h>, for init_fenv_macros
#include <errno.h> // host <errno.h>, for init_errno_macros
#include <stdio.h> // host <stdio.h>, for init_stdio_macros()
#if !defined(_WIN32) && !defined(_WIN64)
#include <dlfcn.h> // host <dlfcn.h>, for init_dlfcn_macros
#include <fcntl.h>      // host POSIX headers, for init_posix_macros
#include <sys/stat.h>
#include <sys/wait.h>
#include <pthread.h>
#include <sched.h>
#include <spawn.h>
#include <dirent.h>
#include <ftw.h>
#include <glob.h>
#include <time.h>
#include <limits.h>
#include <unistd.h>
#endif

#define MAX_PP_NESTING 1000

typedef struct MacroParam MacroParam;
struct MacroParam {
    MacroParam *next;
    char       *name;
};

typedef struct MacroArg MacroArg;
struct MacroArg {
    MacroArg *next;
    char     *name;
    bool      is_va_args;
    int       uses; // occurrences of the parameter in the macro body
    Token    *tok;
};

typedef Token *macro_handler_fn(VirtualMachine *, Token *);

typedef struct Macro Macro;
struct Macro {
    char             *name;
    bool              is_objlike; // Object-like or function-like
    MacroParam       *params;
    char             *va_args_name;
    Token            *body;
    macro_handler_fn *handler;
    bool              is_pp_operator; // __has_*: evaluated by eval_pp_operator
    int               use_count; // number of times this macro has been expanded
    Token *define_tok; // token at the #define site (the macro name token)
    bool   is_guard;   // an include guard of its file
    bool   by_cccc;    // defined where a conditional names __CCCC__
};

static Token *preprocess2(VirtualMachine *vm, Token *tok);

static bool include_claimed(VirtualMachine *vm, const char *name) {
    return vm->include_resolver && vm->include_resolver->claims(name);
}

// A claimed name's local copy, or NULL with the reason in `why`.
static char *include_resolve(VirtualMachine *vm, const char *name, char *why,
                             size_t why_len) {
    return vm->include_resolver->resolve(vm, name, why, why_len);
}
static Macro *find_macro(VirtualMachine *vm, Token *tok);
static bool guarded_by_cccc(VirtualMachine *vm, const File *file);
static void mark_cccc_guarded_file(VirtualMachine *vm, const File *file);
static bool probe_function_definition(Token *tok);
static void queue_file_undef(VirtualMachine *vm, Token *name);
static void queue_comptime_entry(VirtualMachine *vm, ComptimeKind kind,
                                 const char *text_or_name, const File *from);
static HashMap *new_macro_view(VirtualMachine *vm, HashMap table);
static bool file_exists(char *path);
static char *format_relative_path(VirtualMachine *vm, const char *base_file,
                                  const char *filename);
static char *resolve_embedded_relative_header(VirtualMachine *vm,
                                              const char *base_file, const char *filename);
static char *read_include_filename(VirtualMachine *vm, Token **rest, Token *tok,
                                   bool *is_dquote, int *out_len);
char *search_include_paths(VirtualMachine *vm, char *filename, int filename_len,
                           bool is_system);
static long eval_const_expr(VirtualMachine *vm, Token **rest, Token *tok);
static long pp_const_expr(VirtualMachine *vm, Token **rest, Token *expr);
static Token *rewrite_pp_operators(VirtualMachine *vm, Token *tok);
static SyntaxReg *find_pragma_handler(VirtualMachine *vm, Token *tok);
static char *search_include_next(VirtualMachine *vm, char *filename, int start);

// The engine is not in the embedding library.
static void need_comptime(VirtualMachine *vm, Token *tok) {
    if (!vm->comptime_hooks)
        error_tok(vm, tok, "comptime code needs cccc's comptime engine, which "
                           "this program does not have");
}

static bool is_hash(Token *tok) {
    return tok->at_bol && equal(tok, "#");
}

static ComptimeCtxEntry *ctx_top(VirtualMachine *vm) {
    return vm->compiler.comptime.ctx_stack_len
               ? &vm->compiler.comptime.ctx_stack[vm->compiler.comptime.ctx_stack_len - 1]
               : NULL;
}

static void ctx_push(VirtualMachine *vm, ComptimeCtxType type, bool needs_end,
                     File *file, Token *open_tok) {
    if (vm->compiler.comptime.ctx_stack_len == vm->compiler.comptime.ctx_stack_cap) {
        vm->compiler.comptime.ctx_stack_cap =
            vm->compiler.comptime.ctx_stack_cap ? vm->compiler.comptime.ctx_stack_cap * 2 : 4;
        vm->compiler.comptime.ctx_stack =
            realloc(vm->compiler.comptime.ctx_stack,
                    vm->compiler.comptime.ctx_stack_cap * sizeof(ComptimeCtxEntry));
    }
    vm->compiler.comptime.ctx_stack[vm->compiler.comptime.ctx_stack_len++] =
        (ComptimeCtxEntry){type, needs_end, file, open_tok};
}

static HashMap macro_scope_pop(VirtualMachine *vm);

static void ctx_pop(VirtualMachine *vm) {
    ComptimeCtxEntry *top = ctx_top(vm);
    if (top->scoped) {
        hashmap_restore(&vm->compiler.macros, macro_scope_pop(vm));
        vm->compiler.macro_view = top->outer; // the table is as it was
    }
    vm->compiler.comptime.ctx_stack_len--;
}

// Push a new suite component onto the hierarchical suite path.
// Composites current_suite + "/" + name and saves the previous strlen so
// suite_pop can truncate back without re-joining.  open_tok is saved to
// produce a useful "unclosed suite begin" error pointing at the pragma line.
static void suite_push(VirtualMachine *vm, const char *name, Token *open_tok) {
    size_t prev =
        vm->compiler.test.current_suite ? strlen(vm->compiler.test.current_suite) : 0;
    // Grow the entry-stack if needed.
    if (vm->compiler.test.suite_stack_len == vm->compiler.test.suite_stack_cap) {
        vm->compiler.test.suite_stack_cap =
            vm->compiler.test.suite_stack_cap ? vm->compiler.test.suite_stack_cap * 2 : 4;
        vm->compiler.test.suite_len_stack =
            realloc(vm->compiler.test.suite_len_stack,
                    vm->compiler.test.suite_stack_cap *
                        sizeof(*vm->compiler.test.suite_len_stack));
    }
    vm->compiler.test.suite_len_stack[vm->compiler.test.suite_stack_len++] =
        (struct SuiteLenEntry){prev, open_tok};
    // Build new composite path: prev + "/" + name (or just name at depth 0).
    size_t namelen = strlen(name);
    size_t sep     = prev ? 1 : 0; // '/' separator needed when joining
    size_t need    = prev + sep + namelen + 1;
    char  *buf     = realloc(vm->compiler.test.current_suite, need);
    if (sep)
        buf[prev] = '/';
    memcpy(buf + prev + sep, name, namelen + 1);
    vm->compiler.test.current_suite = buf;
}

// Pop the innermost suite level, restoring current_suite to its previous path.
// Must only be called when suite_stack_len > 0.
static void suite_pop(VirtualMachine *vm) {
    size_t prev =
        vm->compiler.test.suite_len_stack[--vm->compiler.test.suite_stack_len].prev_len;
    if (prev == 0) {
        // Popped back to top-level: no active suite.
        free(vm->compiler.test.current_suite);
        vm->compiler.test.current_suite = NULL;
    } else {
        // Truncate the composite path at the saved length.
        vm->compiler.test.current_suite[prev] = '\0';
    }
}

// Stack of vm->compiler.macros snapshots used to isolate #define/#undef
// directives inside individual [[cccc::comptime]] function bodies from each
// other. Pushed/popped by TK_MACRO_SCOPE_PUSH/POP marker tokens
// synthesized in expand_comptime_program.
static void macro_scope_push(VirtualMachine *vm, HashMap snap) {
    if (vm->compiler.comptime.macro_scope_stack_len ==
        vm->compiler.comptime.macro_scope_stack_cap) {
        vm->compiler.comptime.macro_scope_stack_cap =
            vm->compiler.comptime.macro_scope_stack_cap
                ? vm->compiler.comptime.macro_scope_stack_cap * 2
                : 4;
        vm->compiler.comptime.macro_scope_stack =
            realloc(vm->compiler.comptime.macro_scope_stack,
                    vm->compiler.comptime.macro_scope_stack_cap * sizeof(HashMap));
    }
    vm->compiler.comptime.macro_scope_stack[vm->compiler.comptime.macro_scope_stack_len++] = snap;
}

static HashMap macro_scope_pop(VirtualMachine *vm) {
    // Underflow means a TK_MACRO_SCOPE_PUSH/POP pair went unbalanced
    // upstream -- e.g. extraction-swallow bug jumped a later
    // extraction pass over a PUSH marker. That bug is fixed at the source,
    // but this guard turns any future imbalance into a diagnostic instead
    // of a NULL-based read.
    if (vm->compiler.comptime.macro_scope_stack_len == 0)
        error("internal error: unbalanced compile-time macro scope stack");
    return vm->compiler.comptime.macro_scope_stack[--vm->compiler.comptime.macro_scope_stack_len];
}

// Some preprocessor directives such as #include allow extraneous
// tokens before newline. This function skips such tokens.
static Token *skip_line(VirtualMachine *vm, Token *tok) {
    if (tok->at_bol || tok->kind == TK_EOF)
        return tok;
    warn_tok(vm, tok, CCCC_WARN_EXTRA_TOKENS, "extra tokens after directive");
    // Defence in depth: every token list this walks is expected to end in a
    // TK_EOF with at_bol set (the tokenizer sets it on the real EOF; any
    // synthesized token list must too -- see copy_macro_token_bol() in
    // src/cccc/macros.c). Stop at TK_EOF rather than walking a chunk boundary
    // that lost at_bol and dereferencing past the end of the list -- callers
    // all assume the returned token is dereferenceable, so fall back to the
    // last TK_EOF seen (or tok itself if the walk never finds one) instead
    // of NULL.
    Token *last = tok;
    while (tok && tok->kind != TK_EOF && !tok->at_bol) {
        last = tok;
        tok  = tok->next;
    }
    return tok ? tok : last;
}

// a captured `#include` line's operand can carry incidental internal
// whitespace CCCC's own tokenizer tolerates (`#include < glob.h>` compiles
// fine under CCCC -- read_include_filename()/join_tokens() skip the
// separator before the *first* filename token, so the resolved path is
// still exactly "glob.h") but a real host cc's preprocessor does not: it
// treats the `<...>`/`"..."` span as one opaque header-name token, so a
// leading space makes it look for a file literally named " glob.h" and
// fail ("' glob.h' file not found, did you mean 'glob.h'?"). Strip
// whitespace immediately inside the two delimiters, in place -- a header
// name can never legally contain a space itself (POSIX/C), so this can't
// be over-eager. Applied to the fully-assembled line so it covers both
// copiers below (the first delimiter found here is always the operand's own).
static void normalize_include_operand_spacing(char *line) {
    if (!line || line[0] != '#')
        return;
    char *p = line + 1;
    while (*p == ' ' || *p == '\t')
        p++;
    if (strncmp(p, "include", 7) != 0)
        return;
    p          += 7;
    char *open  = strpbrk(p, "<\"");
    if (!open)
        return;
    char  close_ch = (*open == '<') ? '>' : '"';
    char *start    = open + 1;
    char *end      = strchr(start, close_ch);
    if (!end)
        return;
    char *content = start;
    while (content < end && (*content == ' ' || *content == '\t'))
        content++;
    char *content_end = end;
    while (content_end > content &&
           (content_end[-1] == ' ' || content_end[-1] == '\t'))
        content_end--;
    if (content == start && content_end == end)
        return;                                         // nothing to strip
    size_t content_len = (size_t)(content_end - content);
    memmove(start, content, content_len);
    memmove(start + content_len, end, strlen(end) + 1); // +1 for NUL
}

// Copies the directive up to its real end of line. A newline inside a block
// comment is replaced by a space so the copy stays one physical line.
static char *copy_raw_directive_line(VirtualMachine *vm, Token *start) {
    char *end = start->loc;
    while (*end && *end != '\n') {
        if (*end == '"' || *end == '\'') {
            char quote = *end++;
            while (*end && *end != '\n' && *end != quote)
                end += (*end == '\\' && end[1] && end[1] != '\n') ? 2 : 1;
            if (*end == quote)
                end++;
        } else if (end[0] == '/' && end[1] == '/') {
            while (*end && *end != '\n')
                end++;
        } else if (end[0] == '/' && end[1] == '*') {
            char *close = strstr(end + 2, "*/");
            end         = close ? close + 2 : end + strlen(end);
        } else {
            end++;
        }
    }
    if (end > start->loc && end[-1] == '\r')
        end--;
    char *line = arena_strndup(vm, start->loc, end - start->loc);
    for (char *p = line; *p; p++)
        if (*p == '\n' || *p == '\r')
            *p = ' ';
    normalize_include_operand_spacing(line);
    return line;
}

// a `{`/`}` seen while streaming ordinary tokens through preprocess2
// bumps/drops *depth (a local to preprocess2(), threaded through every
// token-append site so it stays valid across an #include's spliced-in
// tokens too -- there is no recursive call to unwind). The decrement is
// clamped at zero rather than allowed to go negative: a missed `{` this
// pass doesn't know how to see (there isn't one -- ordinary tokens are
// literally every non-directive token in the TU) must degrade to today's
// behaviour for the rest of the file, never leave *depth permanently
// stuck below the true nesting and start silently dropping legitimate
// file-scope `#include`s later on.
static void track_brace_depth(int *depth, Token *tok) {
    if (tok->kind != TK_PUNCT || tok->len != 1)
        return;
    if (tok->loc[0] == '{')
        (*depth)++;
    else if (tok->loc[0] == '}' && *depth > 0)
        (*depth)--;
}

// true if `line` (a raw captured directive line, `#...`) is a
// `#define` or `#undef` -- the same two-keyword textual test
// serialize_program.c's line_macro_name_is_non_ascii()/
// line_is_threads_h_private_alias_directive() already apply to a flattened
// directive line, duplicated here rather than shared across the two files
// (push_emit_directive below is the only caller, and the match is two
// lines). See push_emit_directive's own comment for why this matters.
static bool line_is_define_or_undef_directive(const char *line) {
    if (!line || line[0] != '#')
        return false;
    const char *p = line + 1;
    while (*p == ' ' || *p == '\t')
        p++;
    static const char *const kw[] = {"define", "undef"};
    for (size_t i = 0; i < sizeof(kw) / sizeof(kw[0]); i++) {
        size_t len = strlen(kw[i]);
        if (strncmp(p, kw[i], len) == 0) {
            char c = p[len];
            if (c == '\0' || c == ' ' || c == '\t')
                return true;
        }
    }
    return false;
}

// The directories of the host's search, for one header.
typedef struct {
    VirtualMachine *vm;
    const char     *path;   // the header
    size_t          prefix; // longest directory that `path` starts with
    const char     *name;   // when set, looked up instead
    bool            found, other;
} HostSearch;

static void host_search_dir(HostSearch *s, const char *dir, size_t len) {
    while (len > 1 && dir[len - 1] == '/')
        len--;
    if (!s->name) {
        if (len + 1 > s->prefix && !strncmp(s->path, dir, len) &&
            s->path[len] == '/')
            s->prefix = len + 1;
        return;
    }
    char *file = arena_format(s->vm, "%.*s/%s", (int)len, dir, s->name);
    if (!file_exists(file))
        return;
    s->found = true;
    if (strcmp(cc_canonical_path_key(s->vm, file),
               cc_canonical_path_key(s->vm, s->path)))
        s->other = true;
}

static int host_search_input(char *name, int len, void *val, void *search) {
    (void)val;
    while (len > 0 && name[len - 1] != '/')
        len--;
    host_search_dir(search, len ? name : ".", len ? (size_t)len : 1);
    return 0;
}

static void host_search(HostSearch *s) {
    StringArray *dirs = &s->vm->compiler.include_paths;
    hashmap_foreach(&s->vm->compiler.command_line_inputs, host_search_input, s);
    for (int i = 0; !s->found && i < dirs->len; i++)
        host_search_dir(s, dirs->data[i], strlen(dirs->data[i]));
}

// A header's quoted #include names a file beside that header; the line is
// replayed elsewhere. Spells it from a directory the host compiler searches,
// or in full where that would find another file.
static char *replayed_include_line(VirtualMachine *vm, const char *header,
                                   char *line) {
    char *open  = strchr(line, '"');
    char *close = open ? strchr(open + 1, '"') : NULL;
    if (!close || open[1] == '/' || strchr(line, '<'))
        return line;
    char      *name = arena_strndup(vm, open + 1, close - open - 1);
    HostSearch s    = {vm, format_relative_path(vm, header, name)};
    if (!file_exists((char *)s.path))
        return line;
    host_search(&s);
    s.name = s.path + s.prefix;
    if (s.prefix)
        host_search(&s);
    if (!s.found || s.other)
        s.name = cc_canonical_path_key(vm, s.path);
    return strcmp(s.name, name) ? arena_format(vm, "#include \"%s\"", s.name)
                                : line;
}

static PendingDirective *push_pending_directive(VirtualMachine *vm,
                                                const char *header, char *line) {
    PendingDirective *p = arena_alloc(&vm->compiler.parser_arena, sizeof *p);
    *p = (PendingDirective){vm->compiler.pending_directives,
                            header,
                            line,
                            NULL,
                            vm->compiler.emit_directives.len,
                            vm->compiler.emit_events_tail};
    return vm->compiler.pending_directives = p;
}

static void push_emit_directive(VirtualMachine *vm, char *line, bool dedup) {
    if (!line)
        return;
    StringArray *arr = &vm->compiler.emit_directives;
    if (dedup) {
        for (int i = 0; i < arr->len; i++) {
            if (strcmp(arr->data[i], line) != 0)
                continue;
            // a later TU capturing the identical #include line text
            // (e.g. a vendored single-header library's own `#include
            // "lib.h"`, re-included by a second TU that never repeats any
            // other directive) used to be a pure no-op here -- the first
            // TU's position always won, permanently. a native build/-m replay
            // every captured directive into ONE accumulated macro
            // namespace, so if any #define/#undef was captured in between
            // (typically that second TU's own `#define FOO_IMPLEMENTATION`
            // ahead of its #include), the surviving line's original
            // position no longer sees that TU's own configuration macro --
            // the body-defining #define ends up replayed AFTER the #include
            // it was meant to configure. Relocate the surviving entry to
            // the end (this TU's own position) instead, so every TU's own
            // #define/#undef capture prior to its own #include of this
            // header is in effect by the time it's replayed. A dedup hit
            // with nothing but ordinary lines in between is unaffected --
            // moving it would be observable for no reason, so it stays put.
            //
            // the search for that #define/#undef used to scan the
            // WHOLE array from i+1 onward, so a totally unrelated #define
            // captured by some other file processed between the two
            // occurrences -- nothing to do with configuring this header --
            // triggered the same relocation. That moves the header's own
            // replay position past every use the FIRST (kept) TU already
            // made of it before that unrelated #define, which is exactly
            // as broken as never relocating at all (src/stdlib/format.h,
            // shared by format_printf.c and format_scanf.c: format_printf.c's
            // own STB_SPRINTF_IMPLEMENTATION #define, captured for
            // stb_sprintf.h and unrelated to format.h, wrongly relocated
            // format.h's #include all the way to format_scanf.c's later
            // position, past format_printf.c's own use of format.h's
            // macros).
            //
            // scoping the search to THIS TU's own captured range
            // (own fix) still isn't precise enough: ANY #define
            // that TU happens to capture anywhere ahead of its own
            // #include -- not just one that actually configures THIS
            // header -- still wrongly wins. src/stdlib/stdio.c is a THIRD
            // includer of format.h, with its own, wholly unrelated
            // `#define CCCC_HAVE_NATIVE_PCT_B 1` guarding an unrelated
            // feature probe earlier in the same file; scoped scan
            // still found it and relocated format.h's #include to stdio.c's
            // position -- later than format_printf.c's own need for it,
            // reproducing the exact same "undeclared identifier" this
            // ticket's predecessor already fixed once. The pattern every
            // real IMPLEMENTATION-style header actually relies on is
            // narrower: the configuring #define is the directive
            // IMMEDIATELY ahead of the TU's own #include (nothing but
            // ordinary, uncaptured code lines between them) -- so only
            // relocate when the single directive captured right before
            // THIS occurrence is itself a #define/#undef, not merely
            // "some define exists somewhere earlier in this TU". A
            // conditional-group shell (#if/#ifdef/.../#endif) is
            // captured too but is never itself a #define/#undef, so
            // stdio.c's `#endif` closing its own __GLIBC_PREREQ guard
            // right before `#include "format.h"` correctly fails this
            // check.
            int tu_starts_n = vm->compiler.emit_directives_tu_starts_count;
            int tu_start =
                tu_starts_n > 0
                    ? vm->compiler.emit_directives_tu_starts[tu_starts_n - 1]
                    : 0;
            bool relocate =
                arr->len > tu_start &&
                line_is_define_or_undef_directive(arr->data[arr->len - 1]);
            if (relocate && i != arr->len - 1) {
                char *existing = arr->data[i];
                memmove(&arr->data[i], &arr->data[i + 1],
                        (size_t)(arr->len - i - 1) * sizeof(char *));
                arr->data[arr->len - 1] = existing;
            }
            return;
        }
    }
    strarray_push(arr, strdup(line));
}

// True for a tool's synthetic file tag (cc_register_private_tag). Such a file
// is never reached through the #include auto-capture path, but
// cc_file_is_cccc_only() also gates record_type_name()'s from_include check,
// where marking it would flip an internal reflection-API type to "must be
// re-derived". Exact match, not a prefix.
static bool is_private_header_tag(const char *filename) {
    return filename && cc_private_tag(filename, NULL);
}

bool cc_file_is_own_header(VirtualMachine *vm, const char *filename) {
    bool own = false;
    // A quote template is the user's own code.
    return cc_file_is_cccc_bundled(vm, filename) ||
           (filename && cc_private_tag(filename, &own) && own);
}

// mark `filename` as containing cccc-only syntax (pragma blocks, comptime
// attributes) -- never valid to hand to a downstream
// system compiler as raw text. See cc_native_build's re-emission filter
// (main.c) and cc_file_is_cccc_only below.
void cc_mark_cccc_only_file(VirtualMachine *vm, const char *filename) {
    if (!filename)
        return;
    hashmap_put(&vm->compiler.cccc_only_files, filename, (void *)1);
    hashmap_deinit(&vm->compiler.cccc_only_cache);
}

// record that `parent` contains a plain #include resolving to
// `child_path`. Used to find a file that, when opened directly by a
// downstream compiler (because cccc auto-re-emitted a raw #include of it),
// would itself open a file containing cccc-only routing syntax -- the
// routing site may be several #include levels deeper than the file cccc
// actually re-emits.
static void record_include_edge(VirtualMachine *vm, const char *parent,
                                const char *child_path) {
    if (!parent || !child_path)
        return;
    StringArray *children = hashmap_get(&vm->compiler.include_children, parent);
    if (!children) {
        children = arena_alloc(&vm->compiler.parser_arena, sizeof(StringArray));
        memset(children, 0, sizeof(StringArray));
        hashmap_put(&vm->compiler.include_children, parent, children);
    }
    arena_strarray_push(vm, children, arena_strdup(vm, child_path));
    // A new edge only changes an answer if it leads to a cccc-only closure.
    if (cc_file_is_cccc_only(vm, child_path))
        hashmap_deinit(&vm->compiler.cccc_only_cache);
}

// Notes an #include for cc_host_reads_file.
static void record_included_from(VirtualMachine *vm, Token *start,
                                 const char *path) {
    if (!vm->compiler.emit_generated_only || !start->file)
        return;
    IncludedFrom *in = arena_alloc(&vm->compiler.parser_arena, sizeof *in);
    const char   *key = cc_canonical_path_key(vm, path);
    *in = (IncludedFrom){hashmap_get(&vm->compiler.included_from, key),
                         start->file->name, guarded_by_cccc(vm, start->file),
                         vm->compiler.emit_events_tail};
    hashmap_put(&vm->compiler.included_from, key, in);
}

static bool host_reads(VirtualMachine *vm, const char *name, HashMap *visited) {
    const char *key = cc_canonical_path_key(vm, name);
    if (cc_file_is_cccc_only(vm, name) || hashmap_get(visited, key))
        return false;
    hashmap_put(visited, key, (void *)1);
    for (IncludedFrom *in = hashmap_get(&vm->compiler.included_from, key); in;
         in = in->next) {
        if (cc_file_is_command_line_input(vm, in->file)) {
            if (!strcmp(in->file, vm->compiler.primary_file->name) ||
                cc_file_is_cccc_only(vm, in->file))
                return true;
        } else if (!strcmp(in->file, CCCC_PRELUDE_FILE) ||
                   // its #includes are printed without its conditionals
                   cc_file_is_cccc_only(vm, in->file) ||
                   (!in->guarded && host_reads(vm, in->file, visited))) {
            return true;
        }
    }
    return false;
}

bool cc_include_is_printed(VirtualMachine *vm, const char *name) {
    IncludedFrom *in = hashmap_get(&vm->compiler.included_from,
                                   cc_canonical_path_key(vm, name));
    while (in && in->next)
        in = in->next;
    return in && (!in->after || in->after->printed);
}

bool cc_host_reads_file(VirtualMachine *vm, const char *name) {
    HashMap visited = {0};
    bool    reads   = host_reads(vm, name, &visited);
    hashmap_deinit(&visited);
    return reads;
}

// true if `filename` itself uses cccc-only routing, or plain-
// #includes (directly or transitively) a file that does. `visited` guards
// against pathological include cycles -- ordinary #include guards normally
// prevent an edge from ever being recorded for a cycle, but this is cheap
// insurance against a false-positive infinite recursion.
static bool file_is_cccc_only_closure(VirtualMachine *vm, const char *filename,
                                      HashMap *visited) {
    if (!filename || hashmap_get(visited, filename))
        return false;
    hashmap_put(visited, filename, (void *)1);
    if (hashmap_get(&vm->compiler.cccc_only_files, filename))
        return true;
    StringArray *children =
        hashmap_get(&vm->compiler.include_children, filename);
    if (!children)
        return false;
    for (int i = 0; i < children->len; i++)
        if (file_is_cccc_only_closure(vm, children->data[i], visited))
            return true;
    return false;
}

// Memoised: the preprocessor asks once per directive, and the walk covers the
// whole include subtree. Only top-level answers are cached (a cycle guard can
// make a nested node's answer incomplete).
bool cc_file_is_cccc_only(VirtualMachine *vm, const char *filename) {
    if (!filename)
        return false;
    uintptr_t cached =
        (uintptr_t)hashmap_get(&vm->compiler.cccc_only_cache, filename);
    if (cached)
        return cached == 2;
    HashMap visited = {0};
    bool    result  = file_is_cccc_only_closure(vm, filename, &visited);
    hashmap_deinit(&visited);
    hashmap_put(&vm->compiler.cccc_only_cache, filename,
                (void *)(uintptr_t)(result ? 2 : 1));
    return result;
}

// mark `filename` (an embedded-header key or an on-disk path) as
// resolving to one of CCCC's own bundled headers -- see
// Compiler.cccc_bundled_files' own comment (vm.h) for why this is a
// distinct question from cc_file_is_cccc_only() above. No transitive
// closure needed here (unlike cccc-only routing, "declared in a bundled
// header" doesn't need to chase through further #includes) -- a straight
// hashmap lookup keyed by the exact File.name the declaration's own token
// carries is sufficient.
static void mark_cccc_bundled_file(VirtualMachine *vm, const char *filename) {
    if (!filename)
        return;
    hashmap_put(&vm->compiler.cccc_bundled_files, filename, (void *)1);
}

bool cc_file_is_cccc_bundled(VirtualMachine *vm, const char *filename) {
    return filename &&
           hashmap_get(&vm->compiler.cccc_bundled_files, filename) != NULL;
}

// mark `path` (any of the resolved-include-target key shapes the
// PP_INCLUDE handler below produces -- an on-disk path or an
// "<embedded>/name" synthetic key) as captured -- i.e. its text really will
// reach the host compiler, either because it is a directly auto-captured
// #include target (see emit_include_paths, populated alongside every call
// site below) or because it is a CCCC bundled header reached one hop
// through a captured, non-bundled includer (the transitive case this
// ticket adds). Canonicalized on the way in, same contract as
// cc_canonical_path_key()'s other callers (pragma_once/captured_paths) --
// path_is_captured() (serialize_type.c) canonicalizes its own query path to
// match.
static void mark_include_target_captured(VirtualMachine *vm, const char *path) {
    if (!path)
        return;
    hashmap_put(&vm->compiler.captured_include_targets,
                cc_canonical_path_key(vm, path), (void *)1);
}

// same suffix-match contract as path_basename_is (serialize_type.c)
// -- duplicated locally (this file has no other reason to depend on the
// serializer) rather than shared.
// The target of an #include that `pending` describes: read by the host through
// the header it is written in.
static void mark_transitive_include_target(VirtualMachine   *vm,
                                           const char       *path,
                                           PendingDirective *pending) {
    pending->path = path;
    mark_include_target_captured(vm, path);
}

// Records an -I directory that resolved one of cccc's own headers.
static void mark_cccc_bundled_include_dir(VirtualMachine *vm, const char *dir) {
    if (!dir)
        return;
    hashmap_put(&vm->compiler.cccc_bundled_include_dirs, dir, (void *)1);
}

// Also true for CCCC's own include directory (it holds cccc/reflection.h)
// when the program included nothing from it: the emitted shims' own
// #includes must still reach the host headers.
bool cc_include_dir_is_cccc_bundled(VirtualMachine *vm, const char *dir) {
    if (!dir)
        return false;
    if (hashmap_get(&vm->compiler.cccc_bundled_include_dirs, dir))
        return true;
    bool own = false;
    for (int i = 0; !own && get_private_header_name(i); i++) {
        char *marker = format("%s/%s", dir, get_private_header_name(i));
        own          = file_exists(marker);
        free(marker);
    }
    if (own)
        mark_cccc_bundled_include_dir(vm, dir);
    return own;
}

// (investigation, filed as part of fix): true when
// `name` is the exact path of one of the files the user listed on the
// command line, as opposed to a header any of them #included. This used to
// be serialize_program.c's file_is_command_line_input() (added by
// investigation); promoted to a shared, exported helper so
// record_type_name() (parse.c) and the preprocessor's auto-capture gate
// (below in this file) can use the exact same test serialize_program.c's
// function passes already use, instead of each comparing against
// vm->compiler.primary_file (pinned to input_files[0] forever,
// cc_preprocess/linker.c) the way they did before -- that mismatch is what
// was about: a type or #include written in input_files[1..N] was
// treated as "not written by the user" and dropped from a native build/-m
// output. Keyed by File.name, which new_file() (tokenize.c) sets to the
// exact string main.c passed to cc_preprocess(), so a straight lookup is
// sufficient -- no path canonicalization is attempted, matching
// cc_file_is_cccc_only() above.
bool cc_file_is_command_line_input(VirtualMachine *vm, const char *name) {
    return name && hashmap_get(&vm->compiler.command_line_inputs, name) != NULL;
}

// reset every bit of per-TU preprocessor state before preprocessing
// the *next* command-line input file (main.c's per-TU loop calls this
// between iterations, never before the first). Without this, #define/
// #undef and #pragma once/include-guard bookkeeping from one .c input
// leaked into every later one sharing this cccc invocation's single
// VirtualMachine -- non-conforming (each translation unit's preprocessing
// is independent per the standard) and the direct cause of own
// repro (a #define in one file, with no #include at all, silently visible
// in another).
//
// The macro table is reset by re-taking a *fresh* deep copy of
// vm->compiler.cli_macro_snapshot (the -D/-U baseline captured once, right
// after CLI processing, in main.c) via hashmap_snapshot -- deliberately
// not a bare hashmap_restore(&vm->compiler.macros,
// vm->compiler.cli_macro_snapshot), which would hand cli_macro_snapshot's
// own bucket array over to vm->compiler.macros (hashmap_restore's contract
// is "install this snapshot", not "copy it") -- corrupting the baseline
// the instant either map is mutated or freed again, and leaving nothing
// for the *third* TU to restore from. hashmap_snapshot deep-copies, so the
// baseline itself is untouched and can be re-taken for every remaining TU.
//
// pragma_once/include_guards/included_headers/guard_macros all own their
// key copies (hashmap_put, not _borrowed -- mirrors the identical ownership
// comment on compile_macro_program's own save/restore of the first two,
// above) so need hashmap_deinit, not _borrowed. cond_incl is a plain
// arena-allocated linked list (push_cond_incl) -- preprocess() itself
// already errors if it's non-NULL at a file's EOF, so a well-formed file
// leaves it NULL anyway; zeroed here defensively in case a recoverable
// per-file error (error_tok_recover) left it non-NULL.
void cc_reset_preprocessor_state_for_next_tu(VirtualMachine *vm) {
    if (vm->compiler.has_cli_macro_snapshot) {
        HashMap fresh = hashmap_snapshot(&vm->compiler.cli_macro_snapshot);
        hashmap_restore(&vm->compiler.macros, fresh);
    } else {
        hashmap_deinit(&vm->compiler.macros);
        memset(&vm->compiler.macros, 0, sizeof(vm->compiler.macros));
    }

    hashmap_deinit(&vm->compiler.pragma_once);
    memset(&vm->compiler.pragma_once, 0, sizeof(vm->compiler.pragma_once));
    hashmap_deinit(&vm->compiler.include_guards);
    memset(&vm->compiler.include_guards, 0,
           sizeof(vm->compiler.include_guards));
    hashmap_deinit(&vm->compiler.included_headers);
    memset(&vm->compiler.included_headers, 0,
           sizeof(vm->compiler.included_headers));
    hashmap_deinit(&vm->compiler.guard_macros);
    memset(&vm->compiler.guard_macros, 0, sizeof(vm->compiler.guard_macros));

    vm->compiler.cond_incl = NULL;

}

static int drop_source_macro_iter(char *key, int keylen, void *val,
                                  void *user_data) {
    Macro *m = (Macro *)val;
    if (m->define_tok)
        hashmap_delete2((HashMap *)user_data, key, keylen);
    return 0;
}

CcPreprocessorState cc_preprocessor_save(VirtualMachine *vm) {
    return (CcPreprocessorState){
        .macros           = hashmap_snapshot(&vm->compiler.macros),
        .pragma_once      = hashmap_snapshot(&vm->compiler.pragma_once),
        .include_guards   = hashmap_snapshot(&vm->compiler.include_guards),
        .included_headers = hashmap_snapshot(&vm->compiler.included_headers),
        .guard_macros     = hashmap_snapshot(&vm->compiler.guard_macros),
        .cond_incl        = vm->compiler.cond_incl,
        .ctx_stack_len    = vm->compiler.comptime.ctx_stack_len,
        .suite_stack_len  = vm->compiler.test.suite_stack_len,
        .const_expr_depth = vm->compiler.pp_const_expr_depth,
        .warnings         = vm->compiler.warnings,
        .warning_errors   = vm->compiler.warning_errors,
    };
}

void cc_preprocessor_restore(VirtualMachine *vm, CcPreprocessorState saved) {
    hashmap_restore(&vm->compiler.macros, saved.macros);
    hashmap_restore(&vm->compiler.pragma_once, saved.pragma_once);
    hashmap_restore(&vm->compiler.include_guards, saved.include_guards);
    hashmap_restore(&vm->compiler.included_headers, saved.included_headers);
    hashmap_restore(&vm->compiler.guard_macros, saved.guard_macros);
    vm->compiler.cond_incl       = saved.cond_incl;
    vm->compiler.comptime.ctx_stack_len   = saved.ctx_stack_len;
    vm->compiler.test.suite_stack_len = saved.suite_stack_len;
    vm->compiler.pp_const_expr_depth  = saved.const_expr_depth;
    vm->compiler.warnings             = saved.warnings;
    vm->compiler.warning_errors       = saved.warning_errors;
}

void cc_preprocessor_discard(CcPreprocessorState *saved) {
    hashmap_deinit(&saved->macros);
    hashmap_deinit(&saved->pragma_once);
    hashmap_deinit(&saved->include_guards);
    hashmap_deinit(&saved->included_headers);
    hashmap_deinit(&saved->guard_macros);
}

typedef struct {
    HashMap    *into, *reread;
    const char *path;
} MergeWalk;

static bool defined_in(Macro *m, const char *path) {
    char buf[PATH_MAX];
    return m->define_tok && realpath(m->define_tok->file->name, buf) &&
           !strcmp(buf, path);
}

static int take_file_macro_iter(char *key, int keylen, void *val, void *data) {
    MergeWalk *w = data;
    if (defined_in(val, w->path))
        hashmap_put2(w->into, key, keylen, val);
    return 0;
}

static int drop_file_macro_iter(char *key, int keylen, void *val, void *data) {
    MergeWalk *w = data;
    Macro     *now = hashmap_get2(w->reread, key, keylen);
    if (defined_in(val, w->path) && !(now && defined_in(now, w->path)))
        hashmap_delete2(w->into, key, keylen);
    return 0;
}

static bool is_system_function_macro(const Macro *m) {
    return !m->is_objlike && !m->handler && m->define_tok &&
           m->define_tok->file && m->define_tok->file->is_system_header;
}

static int seed_macro_iter(char *key, int keylen, void *val, void *data) {
    MergeWalk *w = data;
    Macro     *m = val;
    if (m->define_tok && !m->is_guard && !is_system_function_macro(m) &&
        !defined_in(m, w->path) &&
        !hashmap_get2(w->into, key, keylen))
        hashmap_put2(w->into, key, keylen, m);
    return 0;
}

void cc_preprocessor_seed(VirtualMachine *vm, const char *path) {
    ComptimeQueue *q = &vm->compiler.comptime_pending_includes;
    for (int i = 0; i < q->len; i++) {
        if (!q->data[i].macros || strcmp(q->data[i].source, path))
            continue;
        MergeWalk w = {&vm->compiler.macros, NULL, path};
        hashmap_foreach(q->data[i].macros, seed_macro_iter, &w);
        return;
    }
}

void cc_preprocessor_merge_file(VirtualMachine *vm, HashMap *reread,
                                const char *path) {
    MergeWalk w = {&vm->compiler.macros, reread, path};
    hashmap_foreach(&vm->compiler.macros, drop_file_macro_iter, &w);
    hashmap_foreach(reread, take_file_macro_iter, &w);
}

HashMap *cc_comptime_macros_reread(VirtualMachine *vm, const HashMap *had,
                                   const HashMap *reread, const char *path) {
    HashMap   table = hashmap_snapshot(had);
    MergeWalk w     = {&table, (HashMap *)reread, path};
    hashmap_foreach(&table, drop_file_macro_iter, &w);
    hashmap_foreach(w.reread, take_file_macro_iter, &w);
    return new_macro_view(vm, table);
}

// Starts a clean preprocessor state for re-reading a file in a live session:
// predefined and command-line macros stay, source #defines, include guards and
// #pragma once state go. cc_preprocessor_restore puts the session's own state
// back.
CcPreprocessorState cc_preprocessor_begin_reload(VirtualMachine *vm) {
    CcPreprocessorState saved = cc_preprocessor_save(vm);
    hashmap_foreach(&vm->compiler.macros, drop_source_macro_iter,
                    &vm->compiler.macros);
    hashmap_deinit(&vm->compiler.pragma_once);
    memset(&vm->compiler.pragma_once, 0, sizeof(vm->compiler.pragma_once));
    hashmap_deinit(&vm->compiler.include_guards);
    memset(&vm->compiler.include_guards, 0,
           sizeof(vm->compiler.include_guards));
    hashmap_deinit(&vm->compiler.included_headers);
    memset(&vm->compiler.included_headers, 0,
           sizeof(vm->compiler.included_headers));
    hashmap_deinit(&vm->compiler.guard_macros);
    memset(&vm->compiler.guard_macros, 0, sizeof(vm->compiler.guard_macros));
    vm->compiler.cond_incl = NULL;
    return saved;
}

// Returns true for any #pragma cccc directive. Used to route context-control
// pragmas through handle_pragma_body even when inside an emit block.
static bool is_pragma_cccc(Token *hash) {
    Token *tok = hash->next;
    return tok && equal(tok, "pragma") && equal(tok->next, "cccc");
}

// Returns true for `#pragma pack(...)`. Used to exclude it from the
// auto-capture-and-replay path once CCCC honours it directly
// replaying the raw line would apply it a second time on top of an already
// pack(N)-correct emitted layout, and the auto-capture hoists directives to
// the top of the file, ahead of the structs they were meant to scope.
static bool is_pragma_pack(Token *hash) {
    Token *tok = hash->next;
    return tok && equal(tok, "pragma") && equal(tok->next, "pack");
}

// Returns true for `#pragma GCC visibility ...`. The serializer prints the
// region's visibility on each declaration, so replaying the pragma would
// scope nothing.
static bool is_pragma_visibility(Token *hash) {
    Token *tok = hash->next;
    return tok && equal(tok, "pragma") && equal(tok->next, "GCC") &&
           equal(tok->next->next, "visibility");
}

// Returns true for `#pragma GCC optimize`, `target` and the `*_options`
// pragmas. The serializer prints the options on each function defined in the
// region, so replaying the pragma would scope nothing.
static bool is_pragma_gcc_options(Token *hash) {
    Token *tok = hash->next;
    if (!tok || !equal(tok, "pragma") || !equal(tok->next, "GCC"))
        return false;
    Token *name = tok->next->next;
    return equal(name, "optimize") || equal(name, "target") ||
           equal(name, "push_options") || equal(name, "pop_options") ||
           equal(name, "reset_options");
}

// Returns true for the pragmas that are not replayed at the top: `#pragma
// STDC`, the loop hints and `clang assume_nonnull` (dropped).
static bool is_pragma_positional(Token *hash) {
    Token *tok = hash->next;
    if (!tok || !equal(tok, "pragma"))
        return false;
    tok = tok->next;
    if (equal(tok, "unroll") || equal(tok, "nounroll"))
        return true;
    Token *name = tok->next;
    return (equal(tok, "STDC") && (equal(name, "FP_CONTRACT") ||
                                   equal(name, "FENV_ACCESS") ||
                                   equal(name, "CX_LIMITED_RANGE"))) ||
           (equal(tok, "GCC") && equal(name, "unroll")) ||
           (equal(tok, "clang") && (equal(name, "loop") ||
                                    equal(name, "assume_nonnull")));
}

// Returns true for `#pragma omp ...`. It is ignored, and replaying it at file
// scope would hoist a statement pragma out of its function.
static bool is_pragma_omp(Token *hash) {
    Token *tok = hash->next;
    return tok && equal(tok, "pragma") && equal(tok->next, "omp");
}

static Token *copy_token(VirtualMachine *vm, Token *tok) {
    Token *t = cc_token_alloc(vm);
    token_assign(vm, t, tok);
    t->next  = NULL;
    return t;
}

static Token *new_eof(VirtualMachine *vm, Token *tok) {
    Token *t = copy_token(vm, tok);
    t->kind  = TK_EOF;
    t->len   = 0;
    return t;
}

// A comptime function or variable captured again, as when a header reaches two
// inputs: true when an identical copy is already registered. A different copy
// is an error, except under a reload or REPL redefinition, which replace it.
static bool comptime_capture_is_duplicate(VirtualMachine *vm, Token *at,
                                          const char *kind, const char *name,
                                          const Token *tokens,
                                          const Token *seen, bool same_name) {
    if (!same_name)
        return false;
    if (cc_tokens_same(tokens, seen))
        return true;
    if (!vm->compiler.allow_fn_redefinition)
        error_tok(vm, at,
                  "comptime %s '%s' is already defined differently at %s:%d",
                  kind, name, seen->file ? cc_tok_file((Token *)seen) : "<unknown>",
                  cc_tok_line((Token *)seen));
    return false;
}

// The token after the attribute group at `tok` (`[[...]]`, `@name(...)`,
// `__attribute__` or `__declspec`), or `tok` when none starts there.
static Token *skip_attr_group(Token *tok) {
    const char *open, *close;
    Token      *t = tok;
    if (equal(t, "@") && t->next->kind != TK_EOF) {
        t = t->next->next; // past the name
        if (equal(t, "::"))
            t = t->next->next;
        else if (equal(t, ":") && equal(t->next, ":"))
            t = t->next->next->next;
        if (!equal(t, "("))
            return t;
        open  = "(";
        close = ")";
    } else if (equal(t, "[") && equal(t->next, "[")) {
        open  = "[";
        close = "]";
    } else if ((equal(t, "__attribute__") || equal(t, "__declspec")) &&
               equal(t->next, "(")) {
        open  = "(";
        close = ")";
        t     = t->next;
    } else {
        return tok;
    }
    for (int depth = 0; t->kind != TK_EOF; t = t->next) {
        if (equal(t, open))
            depth++;
        else if (equal(t, close) && --depth == 0)
            return t->next;
    }
    return t;
}

static Token *skip_attr_groups(Token *tok) {
    for (Token *next; (next = skip_attr_group(tok)) != tok; tok = next)
        ;
    return tok;
}

Token *cc_skip_declarator_suffix(Token *tok) {
    if ((equal(tok, "asm") || equal(tok, "__asm") || equal(tok, "__asm__")) &&
        equal(tok->next, "(")) {
        int depth = 0;
        for (Token *t = tok->next; t->kind != TK_EOF; t = t->next) {
            if (equal(t, "("))
                depth++;
            else if (equal(t, ")") && --depth == 0)
                return t->next;
        }
        return tok;
    }
    return skip_attr_group(tok);
}

// The token after the braces at `tok`, or `tok` when none start there.
static Token *skip_brace_group(Token *tok) {
    if (!equal(tok, "{"))
        return tok;
    for (int depth = 0; tok->kind != TK_EOF; tok = tok->next) {
        if (equal(tok, "{"))
            depth++;
        else if (equal(tok, "}") && --depth == 0)
            return tok->next;
    }
    return tok;
}

// The token after a type specifier's parentheses (`typeof(...)`), or `tok`.
static Token *skip_specifier_group(Token *tok) {
    static const char *const words[] = {"typeof",   "typeof_unqual",
                                        "__typeof", "__typeof__",
                                        "_Atomic",  "_BitInt",
                                        "alignas",  "_Alignas"};
    for (size_t i = 0; i < sizeof(words) / sizeof(*words); i++) {
        if (!equal(tok, words[i]) || !equal(tok->next, "("))
            continue;
        Token *t = tok->next;
        for (int depth = 0; t->kind != TK_EOF; t = t->next) {
            if (equal(t, "("))
                depth++;
            else if (equal(t, ")") && --depth == 0)
                return t->next;
        }
        return t;
    }
    return tok;
}

// Whatever may precede a function's name and hold a `name (` of its own.
static Token *skip_declarator_noise(Token *tok) {
    Token *past = skip_attr_group(tok);
    if (past == tok)
        past = skip_specifier_group(tok);
    return past != tok ? past : skip_brace_group(tok);
}

// `int (` and `sizeof (` name no function.
static bool names_function(Token *tok) {
    return tok->kind == TK_IDENT && equal(tok->next, "(") &&
           !is_keyword_name(tok->loc, tok->len);
}

// The name of the function declared at `tok`, or NULL: the first `name (`
// before any `;` or `=`.
static Token *declared_function_name(Token *tok) {
    while (tok && tok->kind != TK_EOF) {
        Token *past = skip_declarator_noise(tok);
        if (past != tok) {
            tok = past;
            continue;
        }
        if (equal(tok, ";") || equal(tok, "="))
            break;
        if (names_function(tok))
            return tok;
        tok = tok->next;
    }
    return NULL;
}

// Extract a [[cccc::comptime]] / __attribute__((comptime)) function definition
// and store it. Returns the token after the function definition (or original
// token on failure).
static Token *extract_macro_function(VirtualMachine *vm, Token *tok,
                                     bool        is_macro_entry,
                                     StringArray attribute_names) {
    need_comptime(vm, tok);

    // Expected format: <return_type> <function_name>(<params>) { <body> }
    // tok should be the first token of the function definition

    Token *start         = tok;
    Token *func_name_tok = NULL;

    // Skip to the function name: find identifier followed by '('
    while (tok && tok->kind != TK_EOF) {
        Token *past = skip_declarator_noise(tok);
        if (past != tok) {
            tok = past;
            continue;
        }
        if (names_function(tok)) {
            func_name_tok = tok;
            break;
        }
        tok = tok->next;
    }

    if (!func_name_tok) {
        error_tok(vm, start,
                  "[[cccc::comptime]]: expected function definition");
        return start;
    }

    bool is_variadic       = false;
    int  fixed_param_count = 0;
    {
        Token *param_start = func_name_tok->next->next;
        Token *param_end   = func_name_tok->next;
        int    depth       = 1;
        while (param_end && param_end->kind != TK_EOF) {
            param_end = param_end->next;
            if (equal(param_end, "("))
                depth++;
            else if (equal(param_end, ")")) {
                depth--;
                if (depth == 0)
                    break;
            }
        }

        if (!param_end || param_end->kind == TK_EOF) {
            error_tok(vm, func_name_tok,
                      "[[cccc::comptime]]: unterminated parameter list");
            return start;
        }

        if (param_start != param_end) {
            bool only_void = param_start->kind == TK_IDENT &&
                             param_start->len == 4 &&
                             strncmp(param_start->loc, "void", 4) == 0 &&
                             param_start->next == param_end;
            if (!only_void) {
                bool saw_segment_token = false;
                int  paren             = 0;
                int  bracket           = 0;
                for (Token *t = param_start; t && t != param_end; t = t->next) {
                    if (equal(t, "("))
                        paren++;
                    else if (equal(t, ")") && paren > 0)
                        paren--;
                    else if (equal(t, "["))
                        bracket++;
                    else if (equal(t, "]") && bracket > 0)
                        bracket--;

                    if (paren == 0 && bracket == 0 && equal(t, "...")) {
                        is_variadic = true;
                        break;
                    }

                    if (paren == 0 && bracket == 0 && equal(t, ",")) {
                        if (saw_segment_token)
                            fixed_param_count++;
                        saw_segment_token = false;
                        continue;
                    }

                    if (paren == 0 && bracket == 0)
                        saw_segment_token = true;
                }
                if (saw_segment_token && !is_variadic)
                    fixed_param_count++;
                else if (saw_segment_token && is_variadic)
                    fixed_param_count++;
            }
        }
    }

    // Extract function name
    char *name =
        arena_alloc(&vm->compiler.parser_arena, func_name_tok->len + 1);
    memcpy(name, func_name_tok->loc, func_name_tok->len);
    name[func_name_tok->len] = '\0';

    // Now find the opening brace of the function body
    int paren_depth = 0;
    tok             = func_name_tok->next; // Start at '('

    // Skip parameter list
    while (tok && tok->kind != TK_EOF) {
        if (equal(tok, "("))
            paren_depth++;
        else if (equal(tok, ")")) {
            paren_depth--;
            if (paren_depth == 0) {
                tok = tok->next;
                break;
            }
        }
        tok = tok->next;
    }

    // Now find the opening brace. Stop at a bodyless declaration's ";"
    // instead of walking past it into whatever follows -- without
    // this, a forward declaration silently swallows the next top-level
    // construct into this function's captured body.
    while (tok && tok->kind != TK_EOF && !equal(tok, "{") && !equal(tok, ";"))
        tok = tok->next;

    if (!equal(tok, "{")) {
        error_tok(vm, start, "[[cccc::comptime]]: expected function body");
        return start;
    }

    Token *body_start = start;

    // Find the closing brace (matching the opening brace)
    int    brace_depth = 0;
    Token *body_end    = tok;
    while (tok && tok->kind != TK_EOF) {
        if (equal(tok, "{"))
            brace_depth++;
        else if (equal(tok, "}")) {
            brace_depth--;
            if (brace_depth == 0) {
                body_end = tok->next;
                break;
            }
        }
        tok = tok->next;
    }

    // Copy tokens from start to body_end
    Token  head = {};
    Token *cur  = &head;
    for (Token *t = body_start; t != body_end && t->kind != TK_EOF;
         t        = t->next) {
        cur = cur->next = copy_token(vm, t);
    }
    cur->next = new_eof(vm, body_end ? body_end : tok);

    // Convert preprocessor tokens to parser tokens (TK_PP_NUM -> TK_NUM, etc.)
    convert_pp_tokens(vm, head.next);

    // Detect void return type: check whether the return-type token is 'void'
    // without a following '*' (which would be a void* pointer, not void
    // return).
    bool is_void_macro = false;
    {
        Token *t = start;
        if (t && t->kind == TK_IDENT && t->len == 4 &&
            strncmp(t->loc, "void", 4) == 0) {
            Token *after = t->next;
            if (after && !equal(after, "*"))
                is_void_macro = true;
        }
    }

    if (!vm->compiler.comptime.in_macro_mode)
        queue_comptime_entry(vm, CC_QUEUED_FUNCTION, name, start->file);

    for (MacroFn *e = vm->compiler.comptime.macro_fns; e != vm->compiler.comptime.macro_fns_floor;
         e          = e->next)
        if (comptime_capture_is_duplicate(vm, func_name_tok, "function", name,
                                          head.next, e->body_tokens,
                                          !strcmp(e->name, name)))
            return body_end ? body_end : tok;

    for (int i = 0; i < attribute_names.len; i++) {
        const char *key = attribute_names.data[i];
        // Handlers may share a word or an option.
        if (!strncmp(key, "word ", 5) || !strncmp(key, "opt ", 4))
            continue;
        for (MacroFn *e = vm->compiler.comptime.macro_fns;
             e != vm->compiler.comptime.macro_fns_floor; e = e->next)
            for (int j = 0; j < e->attribute_names.len; j++)
                if (strcmp(e->name, name) &&
                    !strcmp(e->attribute_names.data[j], key)) {
                    if (!strcmp(key, "struct functions"))
                        error_tok(vm, func_name_tok,
                                  "functions in a struct already have a "
                                  "handler, '%s'",
                                  e->name);
                    error_tok(vm, func_name_tok,
                              "attribute '%s%s' already has a handler, '%s'",
                              strchr(key, ':') ? "" : "cccc::", key, e->name);
                }
    }

    // Create MacroFn entry
    MacroFn *pm = arena_alloc(&vm->compiler.parser_arena, sizeof(MacroFn));
    memset(pm, 0, sizeof(MacroFn));
    pm->name                 = name;
    pm->body_tokens          = head.next;
    pm->compiled_fn          = NULL;
    pm->is_compiled          = false;
    pm->is_macro_entry       = is_macro_entry;
    pm->is_void_macro        = is_void_macro;
    pm->is_variadic          = is_variadic;
    pm->takes_struct_functions =
        attribute_names.len && !strcmp(attribute_names.data[0], "struct functions");
    pm->is_attribute_handler =
        attribute_names.len > 0 && !pm->takes_struct_functions;
    pm->attribute_names      = attribute_names;
    pm->fixed_param_count    = fixed_param_count;
    pm->next                 = vm->compiler.comptime.macro_fns;
    vm->compiler.comptime.macro_fns   = pm;

    if (vm->debug_vm) {
        if (pm->is_attribute_handler)
            printf("Captured comptime function '%s' for attribute '%s'\n", name,
                   pm->attribute_names.data[0]);
        else
            printf("Captured comptime function '%s'\n", name);
    }

    // Return token after the function
    return body_end ? body_end : tok;
}

static bool starts_statement(Token *tok) {
    static const char *const words[] = {"return", "if",       "else",  "while",
                                        "for",    "do",       "switch", "case",
                                        "default", "goto",    "break",
                                        "continue"};
    for (size_t i = 0; i < sizeof(words) / sizeof(*words); i++)
        if (equal(tok, words[i]))
            return true;
    return false;
}

// Extract a [[cccc::comptime]] variable declaration (not a function).
// Extracts tokens up to and including the terminating ';', creates a
// ComptimeVar entry, and returns the token after the ';'.
static Token *extract_comptime_var(VirtualMachine *vm, Token *tok) {
    need_comptime(vm, tok);
    Token *start = tok;

    // Find the variable name: the last identifier before '=' or ';' at depth 0.
    char *name = NULL;
    {
        Token *probe       = tok;
        Token *last_ident  = NULL;
        Token *prev = NULL, *before_name = NULL;
        int    brace_depth = 0, bracket_depth = 0;
        while (probe && probe->kind != TK_EOF) {
            Token *past = skip_attr_group(probe);
            if (past != probe) {
                probe = past;
                continue;
            }
            if (equal(probe, "{"))
                brace_depth++;
            else if (equal(probe, "}"))
                brace_depth--;
            else if (equal(probe, "["))
                bracket_depth++;
            else if (equal(probe, "]"))
                bracket_depth--;
            else if (brace_depth == 0 && bracket_depth == 0) {
                if (equal(probe, "=") || equal(probe, ";"))
                    break;
                if (probe->kind == TK_IDENT) {
                    last_ident  = probe;
                    before_name = prev;
                }
            }
            if (bracket_depth == 0)
                prev = probe;
            probe = probe->next;
        }
        // A declared name follows its type; `x = 1` and `a.b = 1` do not.
        if (starts_statement(start) || !before_name ||
            !(before_name->kind == TK_IDENT || equal(before_name, "}") ||
              equal(before_name, "*") || equal(before_name, "(") ||
              equal(before_name, ")") || equal(before_name, ","))) {
            error_tok(vm, start, "[[cccc::comptime]]: expected a declaration");
            return start;
        }
        name = arena_alloc(&vm->compiler.parser_arena, last_ident->len + 1);
        memcpy(name, last_ident->loc, last_ident->len);
        name[last_ident->len] = '\0';
    }

    // Reject pointer/string comptime vars: these create relocations which
    // the macro program's data segment does not support (scope).
    // Check for '*' at depth 0 before the variable name.
    {
        Token *probe = tok;
        int    depth = 0;
        while (probe && probe->kind != TK_EOF) {
            if (equal(probe, "{"))
                depth++;
            else if (equal(probe, "}"))
                depth--;
            else if (depth == 0) {
                if (equal(probe, "=") || equal(probe, ";"))
                    break;
                if (equal(probe, "*")) {
                    error_tok(
                        vm, probe,
                        "__attribute__((comptime)): pointer/string variables "
                        "are not supported yet (int/float/struct only)");
                    return start;
                }
            }
            probe = probe->next;
        }
    }

    // Extract tokens up to and including the terminating ';'.
    Token  head     = {};
    Token *cur      = &head;
    Token *body_end = NULL;
    {
        int brace_depth = 0;
        for (Token *t = start; t && t->kind != TK_EOF; t = t->next) {
            if (equal(t, "{"))
                brace_depth++;
            else if (equal(t, "}"))
                brace_depth--;
            cur = cur->next = copy_token(vm, t);
            if (brace_depth == 0 && equal(t, ";")) {
                body_end = t->next;
                break;
            }
        }
    }
    if (!body_end) {
        error_tok(
            vm, start,
            "__attribute__((comptime)): variable declaration not terminated");
        return start;
    }
    cur->next = new_eof(vm, body_end);
    convert_pp_tokens(vm, head.next);

    if (!vm->compiler.comptime.in_macro_mode)
        queue_comptime_entry(vm, CC_QUEUED_VARIABLE, name, start->file);

    for (ComptimeVar *e                           = vm->compiler.comptime.comptime_vars;
         e != vm->compiler.comptime.comptime_vars_floor; e = e->next)
        if (comptime_capture_is_duplicate(vm, start, "variable", name,
                                          head.next, e->decl_tokens,
                                          !strcmp(e->name, name)))
            return body_end;

    ComptimeVar *cv =
        arena_alloc(&vm->compiler.parser_arena, sizeof(ComptimeVar));
    memset(cv, 0, sizeof(ComptimeVar));
    cv->name                   = name;
    cv->decl_tokens            = head.next;
    cv->next                   = vm->compiler.comptime.comptime_vars;
    vm->compiler.comptime.comptime_vars = cv;

    if (vm->debug_vm)
        printf("Captured comptime var '%s'\n", name);

    return body_end;
}

static Hideset *new_hideset(VirtualMachine *vm, char *name) {
    Hideset *hs = arena_alloc(&vm->compiler.parser_arena, sizeof(Hideset));
    memset(hs, 0, sizeof(Hideset));
    hs->name = name;
    return hs;
}

static bool hideset_contains(Hideset *hs, char *s, int len);

static Hideset *hideset_union(VirtualMachine *vm, Hideset *hs1, Hideset *hs2) {
    Hideset  head = {};
    Hideset *cur  = &head;

    for (; hs1; hs1 = hs1->next)
        if (!hideset_contains(head.next, hs1->name, strlen(hs1->name)))
            cur = cur->next = new_hideset(vm, hs1->name);
    for (; hs2; hs2 = hs2->next)
        if (!hideset_contains(head.next, hs2->name, strlen(hs2->name)))
            cur = cur->next = new_hideset(vm, hs2->name);
    return head.next;
}

static bool hideset_contains(Hideset *hs, char *s, int len) {
    for (; hs; hs = hs->next)
        if (strlen(hs->name) == len && !strncmp(hs->name, s, len))
            return true;
    return false;
}

static Hideset *hideset_intersection(VirtualMachine *vm, Hideset *hs1,
                                     Hideset *hs2) {
    Hideset  head = {};
    Hideset *cur  = &head;

    for (; hs1; hs1 = hs1->next)
        if (hideset_contains(hs2, hs1->name, strlen(hs1->name)))
            cur = cur->next = new_hideset(vm, hs1->name);
    return head.next;
}

static Token *add_hideset(VirtualMachine *vm, Token *tok, Hideset *hs) {
    Token  head = {};
    Token *cur  = &head;

    for (; tok; tok = tok->next) {
        Token *t   = copy_token(vm, tok);
        t->hideset = hideset_union(vm, t->hideset, hs);
        cur = cur->next = t;
    }
    return head.next;
}

// Links `body` ahead of tok2 in place, without copying tokens.
// The caller owns every token before body's EOF, and the EOF is left alone.
static Token *append_owned(Token *body, Token *tok2) {
    if (body->kind == TK_EOF)
        return tok2;
    Token *last = body;
    while (last->next->kind != TK_EOF)
        last = last->next;
    last->next = tok2;
    return body;
}

// Links a freshly tokenized header (no other owner) ahead of `tok` in place of
// its EOF, without copying tokens.
static Token *splice_fresh(Token *fresh, Token *tok) {
    if (fresh->kind == TK_EOF)
        return tok;
    Token *last = fresh;
    while (last->next->kind != TK_EOF)
        last = last->next;
    last->next = tok;
    return fresh;
}

static Token *skip_cond_incl2(VirtualMachine *vm, Token *tok, int depth) {
    if (depth > MAX_PP_NESTING)
        error_tok(vm, tok, "too many nested conditional includes");

    while (tok->kind != TK_EOF) {
        if (is_hash(tok) &&
            (equal(tok->next, "if") || equal(tok->next, "ifdef") ||
             equal(tok->next, "ifndef"))) {
            tok = skip_cond_incl2(vm, tok->next->next, depth + 1);
            continue;
        }
        if (is_hash(tok) && equal(tok->next, "endif"))
            return tok->next->next;
        tok = tok->next;
    }
    return tok;
}

// Recycles the skipped tokens first..end (exclusive) and relinks the
// directive at `start` past them. Nothing reads them again: the region is
// inactive and a directive line is consumed before the skip begins.
static void release_skipped(VirtualMachine *vm, Token *start, Token *first,
                            Token *end) {
    if (first == end)
        return;
    Token *prev = start;
    while (prev && prev->next != first)
        prev = prev->next;
    Token *last = first;
    while (last->next != end)
        last = last->next;
    if (!prev)
        return;
    prev->next = end;
    cc_token_release(vm, first, last);
}

// Recycles the consumed directive tokens start..end (exclusive). Nothing keeps
// them: callers pass a directive head, not one the conditional stack holds.
static void release_line(VirtualMachine *vm, Token *start, Token *end) {
    Token *last = start;
    while (last->next != end)
        last = last->next;
    cc_token_release(vm, start, last);
}

// Skip until next `#else`, `#elif` or `#endif`.
// Nested `#if` and `#endif` are skipped.
static Token *skip_cond_incl(VirtualMachine *vm, Token *start, Token *tok) {
    Token *first = tok;
    while (tok->kind != TK_EOF) {
        if (is_hash(tok) &&
            (equal(tok->next, "if") || equal(tok->next, "ifdef") ||
             equal(tok->next, "ifndef"))) {
            tok = skip_cond_incl2(vm, tok->next->next, 0);
            continue;
        }

        if (is_hash(tok) &&
            (equal(tok->next, "elif") || equal(tok->next, "elifdef") ||
             equal(tok->next, "elifndef") || equal(tok->next, "else") ||
             equal(tok->next, "endif")))
            break;
        tok = tok->next;
    }
    // The directive's own line is not skipped.
    char *eol = strchr(start->loc, '\n');
    if (eol)
        cc_skip_line_comments(start->file, eol,
                              tok->file == start->file
                                  ? tok->loc
                                  : eol + strlen(eol));
    release_skipped(vm, start, first, tok);
    return tok;
}

// Double-quote a given string and returns it.
static char *quote_string(VirtualMachine *vm, const char *str) {
    int bufsize = 3;
    for (int i = 0; str[i]; i++) {
        if (str[i] == '\\' || str[i] == '"')
            bufsize++;
        bufsize++;
    }

    char *buf = arena_alloc(&vm->compiler.parser_arena, bufsize);
    memset(buf, 0, bufsize);
    char *p = buf;
    *p++    = '"';
    for (int i = 0; str[i]; i++) {
        if (str[i] == '\\' || str[i] == '"')
            *p++ = '\\';
        *p++ = str[i];
    }
    *p++ = '"';
    *p++ = '\0';
    return buf;
}

// A token made up from text rather than read from the source reports at `tmpl`.
static Token *synth_token(VirtualMachine *vm, char *text, Token *tmpl) {
    Token *tok =
        tokenize(vm, new_file(vm, tmpl->file->name, tmpl->file->file_no, text));
    tok_rare_mut(vm, tok)->src_site = tmpl;
    return tok;
}

static Token *new_str_token(VirtualMachine *vm, const char *str, Token *tmpl) {
    return synth_token(vm, quote_string(vm, str), tmpl);
}

// Copy all tokens until the next newline, terminate them with
// an EOF token and then returns them. This function is used to
// create a new list of tokens for `#if` arguments.
static Token *copy_line(VirtualMachine *vm, Token **rest, Token *tok) {
    Token  head = {};
    Token *cur  = &head;

    // Defence in depth: stop at TK_EOF too, not just at_bol -- see the
    // matching comment on skip_line() above. A well-formed token list always
    // has at_bol set on its terminating TK_EOF, so this is normally
    // unreachable; it exists so a future chunk-boundary bug fails safe
    // instead of walking off the end of the list.
    for (; tok->kind != TK_EOF && !tok->at_bol; tok = tok->next)
        cur = cur->next = copy_token(vm, tok);

    cur->next = new_eof(vm, tok);
    if (cur != &head)
        tok_rare_mut(vm, cur->next)->src_site = cur;
    *rest = tok;
    return head.next;
}

static Token *new_num_token(VirtualMachine *vm, int val, Token *tmpl) {
    return synth_token(vm, arena_format(vm, "%d\n", val), tmpl);
}

// Overwrites `t` with the number `val`, keeping its place in the list. The
// number reports at a copy of `t`, which `t` no longer is.
static void replace_with_num(VirtualMachine *vm, Token *t, int val) {
    Token *next = t->next;
    token_assign(vm, t, new_num_token(vm, val, copy_token(vm, t)));
    t->next = next;
}

// Generate comma-separated token sequence from binary data
static Token *generate_embed_tokens(VirtualMachine *vm, unsigned char *data,
                                    size_t size, Token *tmpl) {
    if (size == 0)
        return NULL;

    Token  head = {};
    Token *cur  = &head;

    for (size_t i = 0; i < size; i++) {
        // Create numeric token for this byte
        Token *num_stream = new_num_token(vm, data[i], tmpl);
        // Only take the first token (the number), not EOF
        Token *num = copy_token(vm, num_stream);
        num->next  = NULL;
        cur = cur->next = num;

        // Add comma separator (except after last byte)
        if (i < size - 1) {
            Token *comma = copy_token(vm, tmpl);
            comma->kind  = TK_PUNCT;
            comma->len   = 1;
            comma->loc   = ",";
            cur = cur->next = comma;
        }
    }

    return head.next;
}

// Helper: Check if token list ends with a comma
static bool ends_with_comma(Token *tok) {
    if (!tok)
        return false;

    // Find last token
    Token *last = tok;
    while (last->next)
        last = last->next;

    return last->kind == TK_PUNCT && last->len == 1 && last->loc[0] == ',';
}

// Helper: Check if token list starts with a comma
static bool starts_with_comma(Token *tok) {
    if (!tok)
        return false;

    return tok->kind == TK_PUNCT && tok->len == 1 && tok->loc[0] == ',';
}

// Helper: Create a comma token
static Token *make_comma_token(VirtualMachine *vm, Token *tmpl) {
    Token *comma = copy_token(vm, tmpl);
    comma->kind  = TK_PUNCT;
    comma->len   = 1;
    comma->loc   = ",";
    comma->next  = NULL;
    return comma;
}

// Helper: Append tokens to current position, updating file/line info
static Token *append_tokens(VirtualMachine *vm, Token *cur, Token *tokens,
                            Token *tmpl) {
    for (Token *t = tokens; t; t = t->next) {
        Token *copy = copy_token(vm, t);
        if (tmpl) {
            copy->file    = tmpl->file;
            copy->line_no = tmpl->line_no;
        }
        copy->next = NULL;
        cur = cur->next = copy;
    }
    return cur;
}

static const char emit_marker_name[] = "__builtin_emit_block__";

static Token *append_emit_marker(VirtualMachine *vm, Token *cur, Token *tmpl) {
    Token *tokens = tokenize_string(
        vm, "<cccc-emit>", arena_format(vm, "%s();\n", emit_marker_name));
    for (Token *t = tokens; t && t->kind != TK_EOF; t = t->next) {
        Token *copy   = copy_token(vm, t);
        copy->file    = tmpl->file;
        copy->line_no = tmpl->line_no;
        copy->next    = NULL;
        cur = cur->next = copy;
    }
    return cur;
}

Token *cc_emit_marker_end(Token *tok) {
    if (tok->kind != TK_IDENT || !equal(tok, (char *)emit_marker_name))
        return NULL;
    Token *open = tok->next, *close = open ? open->next : NULL;
    Token *semi = close ? close->next : NULL;
    return semi && equal(open, "(") && equal(close, ")") && equal(semi, ";")
               ? semi->next
               : NULL;
}

Token *cc_drop_emit_markers(Token *tok) {
    for (Token **link = &tok; *link && (*link)->kind != TK_EOF;) {
        Token *end = cc_emit_marker_end(*link);
        if (end)
            *link = end;
        else
            link = &(*link)->next;
    }
    return tok;
}

// Helper: Copy entire token list with updated source location
static Token *copy_token_list(VirtualMachine *vm, Token *tokens, Token *tmpl) {
    if (!tokens)
        return NULL;

    Token  head = {};
    Token *cur  = &head;

    cur         = append_tokens(vm, cur, tokens, tmpl);

    return head.next;
}

// Generate #embed tokens with prefix, suffix, and if_empty support
static Token *generate_embed_tokens_with_params(
    VirtualMachine *vm, unsigned char *data, size_t size, Token *prefix_tokens,
    Token *suffix_tokens, Token *if_empty_tokens, Token *tmpl) {
    // If empty, use if_empty tokens (ignore prefix/suffix)
    if (size == 0) {
        return if_empty_tokens ? copy_token_list(vm, if_empty_tokens, tmpl)
                               : NULL;
    }

    // Non-empty: assemble prefix + bytes + suffix
    Token  head = {};
    Token *cur  = &head;

    // Add prefix tokens
    if (prefix_tokens) {
        cur = append_tokens(vm, cur, prefix_tokens, tmpl);
        // Add comma if prefix doesn't end with one
        if (!ends_with_comma(prefix_tokens)) {
            cur = cur->next = make_comma_token(vm, tmpl);
        }
    }

    // Add byte tokens
    Token *byte_tokens = generate_embed_tokens(vm, data, size, tmpl);
    if (byte_tokens) {
        for (Token *t = byte_tokens; t; t = t->next) {
            cur = cur->next = t;
        }
    }

    // Add suffix tokens
    if (suffix_tokens) {
        // Add comma if suffix doesn't start with one and bytes don't end with
        // one
        if (!starts_with_comma(suffix_tokens) && byte_tokens &&
            !ends_with_comma(byte_tokens)) {
            cur = cur->next = make_comma_token(vm, tmpl);
        }
        cur = append_tokens(vm, cur, suffix_tokens, tmpl);
    }

    return head.next;
}

static bool consume_pp_name(VirtualMachine *vm, Token **rest, Token *tok,
                            char **vendor, char **name) {
    if (tok->kind != TK_IDENT)
        return false;

    Token *first = tok;
    tok          = tok->next;

    if (equal(tok, "::") || (equal(tok, ":") && equal(tok->next, ":"))) {
        tok = equal(tok, "::") ? tok->next : tok->next->next;
        if (tok->kind != TK_IDENT)
            error_tok(vm, tok, "expected identifier after '::'");
        *vendor = arena_strndup(vm, first->loc, first->len);
        *name   = arena_strndup(vm, tok->loc, tok->len);
        *rest   = tok->next;
        return true;
    }

    *vendor = NULL;
    *name   = arena_strndup(vm, first->loc, first->len);
    *rest   = tok;
    return true;
}

static char *resolve_include_probe(VirtualMachine *vm, Token *start,
                                   char *filename, int filename_len,
                                   bool is_dquote) {
    if (filename[0] == '/')
        return filename;

    if (is_dquote) {
        char *relative_path =
            format_relative_path(vm, start->file->name, filename);
        if (file_exists(relative_path))
            return relative_path;
    }

    char *path = search_include_paths(vm, filename, filename_len, !is_dquote);

    if (!path && is_dquote)
        path = search_include_paths(vm, filename, filename_len, true);

    return path;
}

static int eval_has_include(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = skip(vm, tok->next, "(");

    bool  is_dquote;
    int   filename_len;
    char *filename =
        read_include_filename(vm, &tok, tok, &is_dquote, &filename_len);
    tok   = skip(vm, tok, ")");
    *rest = tok;

    // URL probes fetch into the shared cache (cache-first), so a probe
    // answers exactly what a following `#include` of the same URL would
    // do -- including reusing an already-cached copy without network I/O.
    if (include_claimed(vm, filename)) {
        char why[256];
        return include_resolve(vm, filename, why, sizeof why) != NULL;
    }

    char *path =
        resolve_include_probe(vm, start, filename, filename_len, is_dquote);
    if (path && file_exists(path))
        return 1;
    // resolve_include_probe's own current-file-relative branch never
    // resolves a quoted include written inside an embedded header (its
    // base path is the synthetic "<embedded>/..." key, never real on
    // disk) -- without this, __has_include("../stddef.h") from inside
    // an embedded header silently answers false instead of true.
    if (is_dquote) {
        char *embedded = resolve_embedded_relative_header(
            vm, start->file ? start->file->name : NULL, filename);
        if (embedded)
            return 1;
    }
    return 0;
}

static bool is_has_feature_supported(VirtualMachine *vm, char *name) {
    if (!strcmp(name, "c99"))
        return vm->compiler.c_std >= CCCC_STD_C99;
    if (!strcmp(name, "c11"))
        return vm->compiler.c_std >= CCCC_STD_C11;
    if (!strcmp(name, "c23"))
        return vm->compiler.c_std >= CCCC_STD_C23;

    if (!strcmp(name, "c_alignas") || !strcmp(name, "c_alignof") ||
        !strcmp(name, "c_generic_selections") ||
        !strcmp(name, "c_static_assert"))
        return vm->compiler.c_std >= CCCC_STD_C11;

    return false;
}

static long is_has_c_attribute_supported(VirtualMachine *vm, char *name,
                                         const char *vendor) {
    const AttrDef *a = lookup_attr(name, strlen(name));
    if (!a || !attr_in_ns(a, vendor, vendor ? strlen(vendor) : 0))
        return 0;
    if (vendor && !strcmp(vendor, "cccc"))
        return a->apply || a->marker != ATTR_MARK_NONE;
    return a->cat == ATTR_GNU || (vendor && a->cat == ATTR_STD) ? a->has_attr
                                                                : a->date;
}

static int eval_has_name(VirtualMachine *vm, Token **rest, Token *tok,
                         char *kind) {
    tok = skip(vm, tok->next, "(");

    char *vendor;
    char *name;
    if (!consume_pp_name(vm, &tok, tok, &vendor, &name))
        error_tok(vm, tok, "expected identifier");

    if (equal(tok, ",")) {
        tok = tok->next;
        if (vendor)
            error_tok(vm, tok, "expected a single vendor qualifier");
        if (tok->kind != TK_IDENT)
            error_tok(vm, tok, "expected vendor identifier");
        vendor = arena_strndup(vm, tok->loc, tok->len);
        tok    = tok->next;
    }

    tok   = skip(vm, tok, ")");
    *rest = tok;

    if (!strcmp(kind, "__has_feature") || !strcmp(kind, "__has_extension"))
        return is_has_feature_supported(vm, name);
    if (!strcmp(kind, "__has_attribute")) {
        const AttrDef *a = lookup_attr(name, strlen(name));
        return a && a->has_attr;
    }
    if (!strcmp(kind, "__has_builtin"))
        return cc_has_builtin(name, strlen(name));
    if (!strcmp(kind, "__has_c_attribute"))
        return is_has_c_attribute_supported(vm, name, vendor);
    if (!strcmp(kind, "__has_declspec_attribute"))
        // CCCC is not MSVC/clang-cl and supports no __declspec
        // attributes -- always 0, but recognised so real SDK headers using
        // it (seen in the macOS SDK) parse instead of hitting the generic
        // identifier->"0" fallback and corrupting into a bogus function
        // call ("not a function").
        return 0;
    return 0; /* __has_cpp_attribute */
}

// Evaluates one `__has_*` operator call starting at tok. Returns false if
// tok is not one of them or is not followed by `(`; otherwise stores the value
// in *out and the token after the call in *rest.
static bool eval_pp_operator(VirtualMachine *vm, Token **rest, Token *tok,
                             int *out) {
    if (!equal(tok->next, "("))
        return false;

    if (equal(tok, "__has_include")) {
        int result = eval_has_include(vm, &tok, tok);
        *out       = result;
        *rest      = tok;
        return true;
    }

    if (equal(tok, "__has_feature") || equal(tok, "__has_extension") ||
        equal(tok, "__has_attribute") || equal(tok, "__has_builtin") ||
        equal(tok, "__has_c_attribute") || equal(tok, "__has_cpp_attribute") ||
        equal(tok, "__has_declspec_attribute")) {
        char *kind   = arena_strndup(vm, tok->loc, tok->len);
        int   result = eval_has_name(vm, &tok, tok, kind);
        *out         = result;
        *rest        = tok;
        return true;
    }

    // "__has_warning(\"-Wname\")" -- the argument is a string literal,
    // not an identifier, so it can't go through eval_has_name()'s
    // consume_pp_name(). No -W name is queryable this way today;
    // conservatively 0, but recognised so real SDK headers (macOS SDK
    // uses this) parse instead of corrupting into a bogus function
    // call.
    if (equal(tok, "__has_warning")) {
        tok = skip(vm, tok->next, "(");
        if (tok->kind != TK_STR)
            error_tok(vm, tok, "expected a string literal");
        tok   = tok->next;
        tok   = skip(vm, tok, ")");
        *out  = 0;
        *rest = tok;
        return true;
    }

    // "__has_include_next(<foo.h>)" searches from the directory after the
    // one the current file was found in, like #include_next.
    if (equal(tok, "__has_include_next")) {
        Token *op = tok;
        while (op->origin)
            op = op->origin;
        tok = skip(vm, tok->next, "(");
        bool  is_dquote;
        int   filename_len;
        char *filename =
            read_include_filename(vm, &tok, tok, &is_dquote, &filename_len);
        tok   = skip(vm, tok, ")");
        *out  = search_include_next(vm, filename,
                                    op->file ? op->file->include_next_start
                                             : 0) != NULL;
        *rest = tok;
        return true;
    }

    // "__has_embed(filename)" returns 0 (not found), 1 (non-empty), or 2
    // (empty)
    if (equal(tok, "__has_embed")) {
        Token *start = tok;
        tok          = skip(vm, tok->next, "(");

        // Parse filename
        bool  is_dquote;
        int   filename_len;
        char *filename =
            read_include_filename(vm, &tok, tok, &is_dquote, &filename_len);

        tok = skip(vm, tok, ")");

        // Determine result: 0 = not found, 1 = non-empty, 2 = empty
        int result = 0;

        if (include_claimed(vm, filename)) {
            // Judged on the resolved copy, as __has_include is, so both
            // probes agree with each other and with a real `#embed`.
            char  why[256];
            char *cache_path = include_resolve(vm, filename, why, sizeof why);
            if (cache_path) {
                struct stat st;
                if (!stat(cache_path, &st))
                    result = (st.st_size == 0) ? 2 : 1;
            }
        } else {
            char *path = resolve_include_probe(vm, start, filename,
                                               filename_len, is_dquote);

            if (path && file_exists(path)) {
                size_t         file_size;
                unsigned char *data = read_binary_file(vm, path, &file_size);
                if (data) {
                    result = (file_size == 0) ? 2 : 1;
                }
            }
        }

        *out  = result;
        *rest = tok;
        return true;
    }
    return false;
}

// Rewrite `defined(foo)` / `defined foo` / `__has_include(...)` /
// `__has_feature(...)` / `__has_extension(...)` / `__has_attribute(...)` /
// `__has_builtin(...)` / `__has_c_attribute(...)` / `__has_cpp_attribute(...)`
// / `__has_embed(...)` / `__has_declspec_attribute(...)` /
// `__has_warning(...)` / `__has_include_next(...)` into number tokens.
// Shared by read_const_expr() (the pre-expansion pass) and
// eval_const_expr's post-expansion pass: a macro invoked
// inside a #if/#elif expression can itself expand *to* one of these
// operators (e.g. Apple SDK headers wrapping
// `defined(__DRIVERKIT_VERSION_MIN_REQUIRED)` inside their own compat
// macros), so a single pre-expansion rewrite pass misses it and leaves the
// literal `defined`/`__has_*` identifier to fall through the generic
// identifier -> "0" rule further down, corrupting e.g. `defined(FOO)` into
// `0(0)` -- which the parser then rejects as "not a function". Either call
// consumes (rewrites) any operator occurrence it sees, so a given
// occurrence is always handled by exactly one of the two calls, never both:
// a literal top-level one is consumed here by the pre-expansion call before
// macro expansion ever runs; a macro-revealed one is invisible to that
// call (still hidden inside the macro's name) and is instead protected
// from expansion mid-stream (see pp_operand_protect below) so it survives
// intact for the post-expansion call to consume.
//
// an operator that is `__has_*`-shaped but not one CCCC recognises
// (real SDK headers use __has_declspec_attribute/__has_warning/
// __has_include_next, none known before this ticket) fell through the same
// generic identifier -> "0" rule as an ordinary unrecognised identifier,
// with the same "0(...)" / "not a function" corruption. The fallback arm at
// the end of this function now catches any *other* __has_*(...) instead,
// consuming its balanced-paren argument, evaluating to 0, and warning by
// name (single-consumption, as above, means this can't double-fire).
static Token *rewrite_pp_operators(VirtualMachine *vm, Token *tok) {
    Token  head = {};
    Token *cur  = &head;

    while (tok->kind != TK_EOF) {
        // "defined(foo)" or "defined foo" becomes "1" if macro "foo"
        // is defined. Otherwise "0".
        if (equal(tok, "defined")) {
            Token *start     = tok;
            bool   has_paren = consume(vm, &tok, tok->next, "(");

            if (tok->kind != TK_IDENT)
                error_tok(vm, start, "macro name must be an identifier");
            Macro *m = find_macro(vm, tok);
            if (m)
                m->use_count++;
            tok = tok->next;

            if (has_paren)
                tok = skip(vm, tok, ")");

            cur = cur->next = new_num_token(vm, m ? 1 : 0, start);
            continue;
        }

        int    result;
        Token *op_start = tok;
        if (eval_pp_operator(vm, &tok, tok, &result)) {
            cur = cur->next = new_num_token(vm, result, op_start);
            continue;
        }

        // an operator-shaped identifier none of the arms above
        // recognised (e.g. __has_frobnicate -- not a real name, but the
        // same shape as one). Consume its balanced-paren argument (same
        // walk as pp_operand_protect's macro-revealed case below) and
        // evaluate to 0 rather than falling through to the generic
        // identifier -> "0" rule, which would leave the "(args)" behind and
        // corrupt this into a bogus function call.
        //
        if (tok->kind == TK_IDENT && tok->len > 6 &&
            memcmp(tok->loc, "__has_", 6) == 0 && equal(tok->next, "(")) {
            Token *start    = tok;
            char  *name     = arena_strndup(vm, tok->loc, tok->len);
            tok             = tok->next; /* the '(' */
            int paren_depth = 0;
            do {
                if (equal(tok, "("))
                    paren_depth++;
                else if (equal(tok, ")"))
                    paren_depth--;
                tok = tok->next;
            } while (paren_depth > 0 && tok->kind != TK_EOF);
            warn_tok(vm, start, CCCC_WARN_CPP,
                     "unknown preprocessor operator '%s'; assuming 0", name);
            cur = cur->next = new_num_token(vm, 0, start);
            continue;
        }

        cur = cur->next = tok;
        tok             = tok->next;
    }

    cur->next = tok;
    return head.next;
}

static Token *read_const_expr(VirtualMachine *vm, Token **rest, Token *tok) {
    tok = copy_line(vm, rest, tok);
    return rewrite_pp_operators(vm, tok);
}

// Read and evaluate a constant expression.
static long eval_const_expr(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    Token *expr  = read_const_expr(vm, rest, tok->next);
    release_skipped(vm, start, start->next, *rest);
    // defined(...) / __has_include(...) inside expr are rewritten by
    // read_const_expr into synthetic tokens minted via new_num_token(), which
    // allocates a fresh File*. The recursive preprocess2() below must not let
    // comptime/emit block interception see those tokens as "the block's file
    // changed" and auto-close an open block -- bump the depth counter so
    // those interception sites stand down for the duration of this call.
    int saved_depth                  = vm->compiler.pp_const_expr_depth;
    vm->compiler.pp_const_expr_depth = saved_depth + 1;
    expr                             = preprocess2(vm, expr);
    vm->compiler.pp_const_expr_depth = saved_depth;

    // a macro expanded by the preprocess2 call above may
    // itself have introduced a fresh `defined`/`__has_*` operator (one that
    // wasn't there for read_const_expr()'s pre-expansion pass to rewrite).
    // preprocess2() is asked, via pp_const_expr_depth, to leave such an
    // operator and its operand unexpanded (see the depth check in
    // preprocess2() itself), so a second rewrite pass here catches it before
    // the generic identifier -> "0" fallback below would otherwise turn it
    // into a bogus function call.
    expr = rewrite_pp_operators(vm, expr);

    if (expr->kind == TK_EOF)
        error_tok(vm, start, "no expression");

    // [https://www.sigbus.info/n1570#6.10.1p4] The standard requires
    // we replace remaining non-macro identifiers with "0" before
    // evaluating a constant expression. For example, `#if foo` is
    // equivalent to `#if 0` if foo is not defined.
    //
    // C23 §6.10.1 additionally specifies that `true` evaluates to 1
    // and `false` evaluates to 0 in preprocessor constant expressions.
    // In C23 mode these tokens are TK_KEYWORD (not TK_IDENT), so the
    // generic ident→0 pass below would leave them unhandled — producing
    // wrong results (e.g. `#if true` evaluating to 0). Handle them
    // explicitly first, before the generic TK_IDENT fallback.
    for (Token *t = expr; t->kind != TK_EOF; t = t->next) {
        if (equal(t, "true"))
            replace_with_num(vm, t, 1); // C23 §6.10.1: true → pp-number 1
        else if (equal(t, "false") || t->kind == TK_IDENT)
            replace_with_num(vm, t, 0); // C23 §6.10.1: false → pp-number 0
    }

    // Convert pp-numbers to regular numbers
    convert_pp_tokens(vm, expr);

    for (Token *t = expr; t->kind != TK_EOF; t = t->next) {
        if (t->kind == TK_STR)
            error_tok(vm, t, "token '%.*s' is not valid in preprocessor expressions",
                      t->len, t->loc);
        if (t->kind == TK_NUM && is_flonum(tok_lit(t)->ty))
            error_tok(vm, t, "floating constant in preprocessor expression");
    }

    Token *rest2;
    long   val = pp_const_expr(vm, &rest2, expr);
    if (rest2->kind != TK_EOF)
        error_tok(vm, rest2, "extra tokens after #if expression");
    // The expression list is private to this call.
    Token *last = expr;
    while (last->kind != TK_EOF)
        last = last->next;
    cc_token_release(vm, expr, last);
    return val;
}

// The C semantic warnings (-Wlogical-op, -Wtautological-compare, ...) have
// nothing to say about a preprocessor expression, whose operands are macro
// values already expanded to constants.
static long pp_const_expr(VirtualMachine *vm, Token **rest, Token *expr) {
    uint64_t saved        = vm->compiler.warnings;
    vm->compiler.warnings = 0;
    long val              = const_expr(vm, rest, expr);
    vm->compiler.warnings = saved;
    return val;
}

// Whether a conditional's line, before expansion, asks for something only cccc
// has, or for a macro that such a conditional defined.
static bool line_names_cccc(VirtualMachine *vm, Token *tok) {
    for (; tok->kind != TK_EOF && !tok->at_bol; tok = tok->next) {
        if (tok->kind != TK_IDENT)
            continue;
        if (equal(tok, "__CCCC__"))
            return true;
        if (equal(tok, "__has_include") || equal(tok, "__has_c_attribute")) {
            Token *arg = tok->next;
            if (equal(arg, "("))
                arg = arg->next;
            if (arg->kind == TK_STR ? !strncmp(arg->loc, "\"cccc/", 6)
                                    : equal(equal(arg, "<") ? arg->next : arg,
                                            "cccc"))
                return true;
        }
        Macro *m = find_macro(vm, tok);
        if (m && m->by_cccc)
            return true;
    }
    return false;
}

// Whether the host may decide the conditional directive `tok` differently. In
// an input it does not: the output has the branch cccc took.
static bool cccc_decides(VirtualMachine *vm, Token *tok) {
    return line_names_cccc(vm, tok->next) &&
           !cc_file_is_command_line_input(vm, tok->file->name) &&
           !cc_file_is_own_header(vm, tok->file->name);
}

static void note_cccc_decides(CondIncl *ci, bool decides) {
    ci->by_cccc |= decides;
    ci->within_cccc |= decides;
}

// Whether a conditional open in `file` itself depends on cccc.
static bool guarded_by_cccc(VirtualMachine *vm, const File *file) {
    for (CondIncl *ci = vm->compiler.cond_incl; ci; ci = ci->next)
        if (ci->by_cccc && ci->tok->file == file)
            return true;
    return false;
}

// The host would read `file` without code that cccc sees in it, so a native
// build prints its contents instead of the #include.
static void mark_cccc_guarded_file(VirtualMachine *vm, const File *file) {
    if (vm->compiler.emit_generated_only || vm->compiler.comptime.in_macro_mode ||
        vm->compiler.pp_const_expr_depth ||
        hashmap_get(&vm->compiler.cccc_only_files, file->name) ||
        cc_file_is_command_line_input(vm, file->name) ||
        cc_file_is_own_header(vm, file->name))
        return;
    cc_mark_cccc_only_file(vm, file->name);
}

// `file` holds code here, inside a conditional.
static void note_conditional_code(VirtualMachine *vm, const File *file) {
    if (guarded_by_cccc(vm, file))
        mark_cccc_guarded_file(vm, file);
}

static CondIncl *push_cond_incl(VirtualMachine *vm, Token *tok, bool included) {
    CondIncl *ci = arena_alloc(&vm->compiler.parser_arena, sizeof(CondIncl));
    memset(ci, 0, sizeof(CondIncl));
    ci->next               = vm->compiler.cond_incl;
    ci->ctx                = IN_THEN;
    ci->tok                = tok;
    ci->included           = included;
    ci->within_cccc        = ci->next && ci->next->within_cccc;
    vm->compiler.cond_incl = ci;
    return ci;
}

// A macro from a source file does not expand in the compiler's own headers
// (cccc/reflection.h, cccc/testing.h, cccc/building.h, ...), so `#define Node int` leaves the
// comptime API intact. Those headers' own macros and system-header macros
// still expand.
static bool shielded_from_user_macro(const Token *tok, const Macro *m) {
    if (!tok->file ||
        !(tok->file->is_cccc_api ||
          (tok->file->name[0] == '<' && is_private_header_tag(tok->file->name))))
        return false;
    const File *def = m->define_tok ? m->define_tok->file : NULL;
    return def && def->name[0] != '<' && !def->is_system_header &&
           !def->is_cccc_api;
}

static Macro *find_macro(VirtualMachine *vm, Token *tok) {
    if (tok->kind != TK_IDENT)
        return NULL;
    Macro *m = hashmap_get2(&vm->compiler.macros, tok->loc, tok->len);
    return m && shielded_from_user_macro(tok, m) ? NULL : m;
}

static Macro undefined_macro; // an #undef in the comptime macro log

// The captured table no longer matches, and the comptime pass records what the
// entry it is reading changes.
static void note_macro_change(VirtualMachine *vm, const char *name, int len,
                              Macro *m) {
    vm->compiler.macro_view = NULL;
    if (vm->compiler.macro_logging && vm->compiler.comptime.in_macro_mode)
        hashmap_put2(&vm->compiler.macro_log, name, len, m);
}

// Keeps `table` for as long as the VM.
static HashMap *new_macro_view(VirtualMachine *vm, HashMap table) {
    if (vm->compiler.macro_view_count == vm->compiler.macro_view_cap) {
        int cap = vm->compiler.macro_view_cap * 2 + 8;
        vm->compiler.macro_views = realloc(vm->compiler.macro_views,
                                           cap * sizeof(HashMap *));
        if (!vm->compiler.macro_views)
            error("out of memory queueing comptime code");
        vm->compiler.macro_view_cap = cap;
    }
    HashMap *view = malloc(sizeof *view);
    if (!view)
        error("out of memory queueing comptime code");
    *view = table;
    vm->compiler.macro_views[vm->compiler.macro_view_count++] = view;
    return view;
}

void cc_comptime_macros_sweep(VirtualMachine *vm) {
    ComptimeQueue *q    = &vm->compiler.comptime_pending_includes;
    int            kept = 0;
    for (int i = 0; i < vm->compiler.macro_view_count; i++) {
        HashMap *view = vm->compiler.macro_views[i];
        bool     used = view == vm->compiler.macro_view;
        for (int j = 0; j < q->len && !used; j++)
            used = view == q->data[j].macros || view == q->data[j].outer;
        if (used) {
            vm->compiler.macro_views[kept++] = view;
        } else {
            hashmap_deinit(view);
            free(view);
        }
    }
    vm->compiler.macro_view_count = kept;
}

// The live macro table as it stands, shared by what is queued until it changes.
static HashMap *macro_view(VirtualMachine *vm) {
    if (!vm->compiler.macro_view)
        vm->compiler.macro_view = new_macro_view(
            vm, hashmap_snapshot(&vm->compiler.macros));
    return vm->compiler.macro_view;
}

typedef struct {
    // `under` is what the file had where it was written, `outer` what it had
    // outside the block.
    Macro *now, *under, *outer;
} MacroOverlay;

typedef struct {
    const HashMap *view;
    HashMap       *table;
} OverlayApply;

// Include guards go, so the comptime pass reads the headers the file read. So do
// function-like macros of system headers: it re-scans tokens already
// preprocessed, where a header's own redeclaration of `strchr (...)` would
// expand the macro defined further down it.
static int drop_captured_iter(char *key, int keylen, void *val, void *table) {
    Macro *m = val;
    if (m->is_guard || is_system_function_macro(m))
        hashmap_delete2(table, key, keylen);
    return 0;
}

static bool same_macro(Macro *a, Macro *b) {
    if (a == b)
        return true;
    if (a->is_objlike != b->is_objlike || !a->va_args_name != !b->va_args_name)
        return false;
    MacroParam *p = a->params, *q = b->params;
    for (; p && q; p = p->next, q = q->next)
        if (strcmp(p->name, q->name))
            return false;
    if (p || q)
        return false;
    for (Token *x = a->body, *y = b->body;; x = x->next, y = y->next) {
        bool x_end = !x || x->kind == TK_EOF, y_end = !y || y->kind == TK_EOF;
        if (x_end || y_end)
            return x_end == y_end;
        if (x->len != y->len || memcmp(x->loc, y->loc, (size_t)x->len))
            return false;
    }
}

static bool same_definition(Macro *a, Macro *b) {
    return a && b ? same_macro(a, b) : a == b;
}

static int apply_overlay_iter(char *key, int keylen, void *val, void *data) {
    MacroOverlay *o = val;
    OverlayApply *a = data;
    // A header's guard records what the comptime pass has read; any other macro
    // gives way once the file has defined it again.
    Macro *have = hashmap_get2((HashMap *)a->view, key, keylen);
    if (!o->now->is_guard && !same_definition(have, o->under) &&
        !same_definition(have, o->outer))
        return 0;
    if (o->now == &undefined_macro)
        hashmap_delete2(a->table, key, keylen);
    else
        hashmap_put2(a->table, key, keylen, o->now);
    return 0;
}

HashMap cc_comptime_macros(const HashMap *view, HashMap *overlay) {
    HashMap table = hashmap_snapshot(view);
    OverlayApply apply = {view, &table};
    hashmap_foreach((HashMap *)view, drop_captured_iter, &table);
    hashmap_foreach(overlay, apply_overlay_iter, &apply);
    return table;
}

typedef struct {
    VirtualMachine *vm;
    const HashMap  *view, *outer;
    HashMap        *overlay;
} OverlayWalk;

static int record_overlay_iter(char *key, int keylen, void *val, void *data) {
    OverlayWalk  *w = data;
    MacroOverlay *o = arena_alloc(&w->vm->compiler.parser_arena, sizeof *o);
    *o = (MacroOverlay){val, hashmap_get2((HashMap *)w->view, key, keylen),
                        hashmap_get2((HashMap *)w->outer, key, keylen)};
    hashmap_put2(w->overlay, key, keylen, o);
    return 0;
}

void cc_comptime_macros_record(VirtualMachine *vm, const HashMap *view,
                               const HashMap *outer, HashMap *overlay) {
    OverlayWalk w = {vm, view, outer, overlay};
    hashmap_foreach(&vm->compiler.macro_log, record_overlay_iter, &w);
    hashmap_deinit(&vm->compiler.macro_log);
    memset(&vm->compiler.macro_log, 0, sizeof(vm->compiler.macro_log));
}


static const char *walk_macro_uses(VirtualMachine *vm, Token *tok,
                                   HashMap *uses, HashMap *walked,
                                   bool *grew) {
    for (; tok && tok->kind != TK_EOF; tok = tok->next) {
        if (tok->kind != TK_IDENT && tok->kind != TK_KEYWORD)
            continue;
        Macro *m = hashmap_get2(&vm->compiler.macros, tok->loc, tok->len);
        if (!m || shielded_from_user_macro(tok, m) || m->handler || m->is_pp_operator ||
            hashmap_get2(walked, tok->loc, tok->len))
            continue;
        hashmap_put2(walked, tok->loc, tok->len, m);
        Macro *first = hashmap_get2(uses, tok->loc, tok->len);
        if (!first) {
            hashmap_put2(uses, tok->loc, tok->len, m);
            *grew = true;
        } else if (!same_macro(first, m)) {
            return m->name;
        }
        const char *clash = walk_macro_uses(vm, m->body, uses, walked, grew);
        if (clash)
            return clash;
    }
    return NULL;
}

const char *cc_macro_uses(VirtualMachine *vm, Token *tokens, HashMap *uses,
                          bool *grew) {
    HashMap     walked = {};
    const char *clash  = walk_macro_uses(vm, tokens, uses, &walked, grew);
    hashmap_deinit(&walked);
    return clash;
}

static Macro *add_macro(VirtualMachine *vm, char *name, int name_len,
                        bool is_objlike, Token *body, Token *define_tok) {
    Macro *m = arena_alloc(&vm->compiler.parser_arena, sizeof(Macro));
    memset(m, 0, sizeof(Macro));
    // pre-existing bug found (not introduced) while verifying
    // against tests/test_minilua.c's own `-DLUA_USE_JUMPTABLE=0`
    // CCCC_FLAGS: every other caller passes a `name` backed by arena/token
    // storage that outlives this Macro, but define_macro() (below) is
    // reachable from main.c's parse_define(), which heap-allocates `name`
    // for a `-DFOO=bar` command-line define and frees it right after
    // cc_define() returns -- storing that raw pointer here left `m->name`
    // (read by, among others, hideset_union()) dangling the instant the
    // caller freed it. Confirmed via AddressSanitizer (heap-use-after-free,
    // preprocess.c:hideset_union) against unmodified trunk, not just this
    // branch -- a nondeterministic, heap-layout-dependent bug, silent until
    // something else's allocation pattern (here, own new serializer
    // arrays) shifted enough to land on freed memory. A copy here is safe
    // for every caller (the arena never frees), so always duplicate rather
    // than special-case the one caller that doesn't already own long-lived
    // storage.
    m->name       = arena_strndup(vm, name, name_len);
    m->is_objlike = is_objlike;
    m->body       = body;
    m->define_tok = define_tok;
    m->is_guard = hashmap_get2(&vm->compiler.guard_macros, name, name_len);
    hashmap_put2(&vm->compiler.macros, name, name_len, m);
    note_macro_change(vm, m->name, name_len, m);
    return m;
}

// glibc's `#define sa_handler __sigaction_handler.sa_handler`. The AST holds
// the expansion, so serialized output spells the member path and the host
// preprocessor would expand its final `sa_handler` a second time.
static void note_member_alias_macro(VirtualMachine *vm, Token *name_tok,
                                    Token *body) {
    if (!name_tok->file || !name_tok->file->is_system_header)
        return;
    Token *last  = NULL;
    int    count = 0;
    for (Token *t = body; t && t->kind != TK_EOF; t = t->next, count++) {
        bool want_ident = count % 2 == 0;
        if (want_ident ? t->kind != TK_IDENT : !equal(t, "."))
            return;
        last = t;
    }
    if (count < 3 || count % 2 == 0 || last->len != name_tok->len ||
        memcmp(last->loc, name_tok->loc, name_tok->len))
        return;
    for (MemberAlias *a = vm->compiler.member_aliases; a; a = a->next)
        if (strlen(a->name) == (size_t)name_tok->len &&
            !memcmp(a->name, name_tok->loc, name_tok->len))
            return;
    MemberAlias *a =
        arena_alloc(&vm->compiler.parser_arena, sizeof(MemberAlias));
    a->name = arena_strndup(vm, name_tok->loc, name_tok->len);
    a->next = vm->compiler.member_aliases;
    vm->compiler.member_aliases = a;
}

static int member_alias_cmp(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

char **cc_member_alias_macro_names(VirtualMachine *vm) {
    int n = 0;
    for (MemberAlias *a = vm->compiler.member_aliases; a; a = a->next)
        n++;
    char **names =
        arena_alloc(&vm->compiler.parser_arena, (n + 1) * sizeof(char *));
    n = 0;
    for (MemberAlias *a = vm->compiler.member_aliases; a; a = a->next)
        names[n++] = a->name;
    names[n] = NULL;
    qsort(names, n, sizeof(char *), member_alias_cmp);
    return names;
}

static MacroParam *read_macro_params(VirtualMachine *vm, Token **rest,
                                     Token *tok, char **va_args_name) {
    MacroParam  head = {};
    MacroParam *cur  = &head;

    while (!equal(tok, ")")) {
        if (cur != &head)
            tok = skip(vm, tok, ",");

        if (equal(tok, "...")) {
            *va_args_name = "__VA_ARGS__";
            *rest         = skip(vm, tok->next, ")");
            return head.next;
        }

        if (tok->kind != TK_IDENT)
            error_tok(vm, tok, "expected an identifier");

        if (equal(tok->next, "...")) {
            *va_args_name = arena_strndup(vm, tok->loc, tok->len);
            *rest         = skip(vm, tok->next->next, ")");
            return head.next;
        }

        MacroParam *m =
            arena_alloc(&vm->compiler.parser_arena, sizeof(MacroParam));
        memset(m, 0, sizeof(MacroParam));
        m->name = arena_strndup(vm, tok->loc, tok->len);
        cur = cur->next = m;
        tok             = tok->next;
    }

    *rest = tok->next;
    return head.next;
}

static void read_macro_definition(VirtualMachine *vm, Token **rest,
                                  Token *tok) {
    if (tok->kind != TK_IDENT)
        error_tok(vm, tok, "macro name must be an identifier");
    char  *name     = arena_strndup(vm, tok->loc, tok->len);
    int    name_len = tok->len; // Save name length before moving tok
    Token *name_tok = tok;      // Save for define_tok
    tok             = tok->next;

    Macro *m;
    if (!tok->has_space && equal(tok, "(")) {
        // Function-like macro
        char       *va_args_name = NULL;
        MacroParam *params =
            read_macro_params(vm, &tok, tok->next, &va_args_name);

        m = add_macro(vm, name, name_len, false, copy_line(vm, rest, tok),
                      name_tok);
        m->params       = params;
        m->va_args_name = va_args_name;
    } else {
        // Object-like macro
        m = add_macro(vm, name, name_len, true, copy_line(vm, rest, tok),
                      name_tok);
        note_member_alias_macro(vm, name_tok, m->body);
    }
    m->by_cccc = guarded_by_cccc(vm, name_tok->file);
    // The macro keeps name_tok (define_tok) and copies of its body; the rest
    // of the line is dead.
    release_skipped(vm, name_tok, name_tok->next, *rest);
}

// Reads one argument. With `owned` the argument's tokens are the caller's
// stream and are cut out in place; otherwise they are copied.
static MacroArg *read_macro_arg_one(VirtualMachine *vm, Token **rest,
                                    Token *tok, bool read_rest, bool owned) {
    Token  head  = {};
    Token *cur   = &head;
    int    level = 0;

    for (;;) {
        if (level == 0 && equal(tok, ")"))
            break;
        if (level == 0 && !read_rest && equal(tok, ","))
            break;

        if (tok->kind == TK_EOF)
            error_tok(vm, tok, "premature end of input in macro argument list");

        if (equal(tok, "("))
            level++;
        else if (equal(tok, ")"))
            level--;

        if (owned) {
            if (cur == &head)
                head.next = tok;
            cur = tok;
        } else {
            cur = cur->next = copy_token(vm, tok);
        }
        tok = tok->next;
    }

    cur->next     = new_eof(vm, tok);

    MacroArg *arg = arena_alloc(&vm->compiler.parser_arena, sizeof(MacroArg));
    memset(arg, 0, sizeof(MacroArg));
    arg->tok = head.next;
    *rest    = tok;
    return arg;
}

static MacroArg *read_macro_args(VirtualMachine *vm, Token **rest, Token *tok,
                                 MacroParam *params, char *va_args_name) {
    Token *start     = tok;
    Token *lparen    = tok->next;
    tok              = lparen->next;

    MacroArg    head = {};
    MacroArg   *cur  = &head;

    MacroParam *pp   = params;
    for (; pp; pp = pp->next) {
        if (cur != &head) {
            Token *comma = tok;
            tok          = skip(vm, tok, ",");
            cc_token_release(vm, comma, comma);
        }
        cur = cur->next = read_macro_arg_one(vm, &tok, tok, false, true);
        cur->name       = pp->name;
    }

    if (va_args_name) {
        MacroArg *arg;
        if (equal(tok, ")")) {
            arg = arena_alloc(&vm->compiler.parser_arena, sizeof(MacroArg));
            memset(arg, 0, sizeof(MacroArg));
            arg->tok = new_eof(vm, tok);
        } else {
            if (pp != params) {
                Token *comma = tok;
                tok          = skip(vm, tok, ",");
                cc_token_release(vm, comma, comma);
            }
            arg = read_macro_arg_one(vm, &tok, tok, true, true);
        }
        arg->name = va_args_name;
        ;
        arg->is_va_args = true;
        cur = cur->next = arg;
    } else if (pp) {
        error_tok(vm, start, "too many arguments to macro '%.*s'", start->len,
                  start->loc);
    }

    skip(vm, tok, ")");
    *rest       = tok;
    start->next = NULL;
    cc_token_release(vm, lparen, lparen);
    return head.next;
}

// Copies the EOF-terminated list `tok`, EOF included.
static Token *copy_list(VirtualMachine *vm, Token *tok) {
    Token  head = {};
    Token *cur  = &head;
    for (; tok->kind != TK_EOF; tok = tok->next)
        cur = cur->next = copy_token(vm, tok);
    cur->next = new_eof(vm, tok);
    return head.next;
}

static MacroArg *find_arg(MacroArg *args, Token *tok) {
    for (MacroArg *ap = args; ap; ap = ap->next)
        if (tok->len == strlen(ap->name) &&
            !strncmp(tok->loc, ap->name, tok->len))
            return ap;
    return NULL;
}

// Concatenates all tokens in `tok` and returns a new string.
static char *join_tokens(VirtualMachine *vm, Token *tok, Token *end,
                         int *out_len) {
    // Compute the length of the resulting token.
    int len = 1;
    for (Token *t = tok; t != end && t->kind != TK_EOF; t = t->next) {
        if (t != tok && t->has_space)
            len++;
        len += t->len;
    }

    char *buf = arena_alloc(&vm->compiler.parser_arena, len);
    memset(buf, 0, len);

    // Copy token texts.
    int pos = 0;
    for (Token *t = tok; t != end && t->kind != TK_EOF; t = t->next) {
        if (t != tok && t->has_space)
            buf[pos++] = ' ';
        strncpy(buf + pos, t->loc, t->len);
        pos += t->len;
    }
    buf[pos] = '\0';
    if (out_len)
        *out_len = pos;
    return buf;
}

// Concatenates all tokens in `arg` and returns a new string token.
// This function is used for the stringizing operator (#).
static Token *stringize(VirtualMachine *vm, Token *hash, Token *arg) {
    for (Token *t = arg; t->kind != TK_EOF; t = t->next)
        if (t->kind == TK_RAW)
            error_tok(vm, t, "backtick text cannot be stringized");
        else if (t->kind == TK_STRAY && cc_is_stray_quote(t))
            cc_report_deferred(vm, t);

    // Create a new string token. We need to set some value to its
    // source location for error reporting function, so we use a macro
    // name token as a template.
    char *s = join_tokens(vm, arg, NULL, NULL);
    return new_str_token(vm, s, hash);
}

// Concatenate two tokens to create a new token.
static Token *paste(VirtualMachine *vm, Token *lhs, Token *rhs, Token *use) {
    // Paste the two tokens.
    char *buf =
        arena_format(vm, "%.*s%.*s", lhs->len, lhs->loc, rhs->len, rhs->loc);

    // The pasted token reports at the left operand, which is not stamped with
    // its macro use yet.
    Token *site = copy_token(vm, lhs);
    if (!site->origin)
        site->origin = use;

    // Tokenize the resulting string.
    Token *tok =
        tokenize(vm, new_file(vm, lhs->file->name, lhs->file->file_no, buf));
    if (tok->next->kind != TK_EOF)
        error_tok(vm, site, "pasting forms '%s', an invalid token", buf);
    tok_rare_mut(vm, tok)->src_site = site;
    return tok;
}

static bool has_varargs(MacroArg *args) {
    for (MacroArg *ap = args; ap; ap = ap->next)
        if (strncmp(ap->name, "__VA_ARGS__", sizeof("__VA_ARGS__")) == 0)
            return ap->tok->kind != TK_EOF;
    return false;
}

// A token substituted from a macro argument keeps its own spelling in
// diagnostics; one that already came out of an expansion keeps that origin.
static Token *arg_token(Token *t) {
    if (!t->origin)
        t->from_arg = true;
    return t;
}

// Replace func-like macro parameters with given arguments.
static Token *subst(VirtualMachine *vm, Token *tok, MacroArg *args,
                    Token *use) {
    Token  head = {};
    Token *cur  = &head;

    if (args)
        for (Token *t = tok; t->kind != TK_EOF; t = t->next) {
            MacroArg *a = find_arg(args, t);
            if (a)
                a->uses++;
        }

    while (tok->kind != TK_EOF) {
        // "#" followed by a parameter is replaced with stringized actuals.
        if (equal(tok, "#")) {
            MacroArg *arg = find_arg(args, tok->next);
            if (!arg)
                error_tok(vm, tok->next,
                          "'#' is not followed by a macro parameter");
            cur = cur->next = stringize(vm, tok, arg->tok);
            tok             = tok->next->next;
            continue;
        }

        // [GNU] If __VA_ARG__ is empty, `,##__VA_ARGS__` is expanded
        // to the empty token list. Otherwise, its expaned to `,` and
        // __VA_ARGS__.
        if (equal(tok, ",") && equal(tok->next, "##")) {
            MacroArg *arg = find_arg(args, tok->next->next);
            if (arg && arg->is_va_args) {
                if (arg->tok->kind == TK_EOF) {
                    tok = tok->next->next->next;
                } else {
                    cur = cur->next = copy_token(vm, tok);
                    tok             = tok->next->next;
                }
                continue;
            }
        }

        if (equal(tok, "##")) {
            if (cur == &head)
                error_tok(vm, tok,
                          "'##' cannot appear at start of macro expansion");

            if (tok->next->kind == TK_EOF)
                error_tok(vm, tok,
                          "'##' cannot appear at end of macro expansion");

            MacroArg *arg = find_arg(args, tok->next);
            if (arg) {
                if (arg->tok->kind != TK_EOF) {
                    *cur = *paste(vm, cur, arg->tok, use);
                    for (Token *t = arg->tok->next; t->kind != TK_EOF;
                         t        = t->next)
                        cur = cur->next = arg_token(copy_token(vm, t));
                }
                tok = tok->next->next;
                continue;
            }

            *cur = *paste(vm, cur, tok->next, use);
            tok  = tok->next->next;
            continue;
        }

        MacroArg *arg = find_arg(args, tok);

        if (arg && equal(tok->next, "##")) {
            Token *rhs = tok->next->next;

            if (arg->tok->kind == TK_EOF) {
                MacroArg *arg2 = find_arg(args, rhs);
                if (arg2) {
                    for (Token *t = arg2->tok; t->kind != TK_EOF; t = t->next)
                        cur = cur->next = arg_token(copy_token(vm, t));
                } else {
                    cur = cur->next = copy_token(vm, rhs);
                }
                tok = rhs->next;
                continue;
            }

            for (Token *t = arg->tok; t->kind != TK_EOF; t = t->next)
                cur = cur->next = arg_token(copy_token(vm, t));
            tok = tok->next;
            continue;
        }

        // If __VA_ARG__ is empty, __VA_OPT__(x) is expanded to the
        // empty token list. Otherwise, __VA_OPT__(x) is expanded to x.
        if (equal(tok, "__VA_OPT__") && equal(tok->next, "(")) {
            MacroArg *arg =
                read_macro_arg_one(vm, &tok, tok->next->next, true, false);
            if (has_varargs(args)) {
                // Manually substitute parameters in __VA_OPT__ content
                for (Token *t = arg->tok; t->kind != TK_EOF; t = t->next) {
                    MacroArg *a = find_arg(args, t);
                    if (a) {
                        // Expand and copy the parameter's tokens
                        Token *e = preprocess2(vm, copy_list(vm, a->tok));
                        while (e->kind != TK_EOF) {
                            Token *next = e->next;
                            cur = cur->next = arg_token(e);
                            e               = next;
                        }
                        cc_token_release(vm, e, e);
                    } else {
                        // Not a parameter, just copy the token
                        cur = cur->next = copy_token(vm, t);
                    }
                }
            }
            tok = skip(vm, tok, ")");
            continue;
        }

        // Handle a macro token. Macro arguments are completely macro-expanded
        // before they are substituted into a macro body.
        if (arg) {
            // The argument list is the caller's own, so a parameter used once
            // is expanded in place rather than copied.
            Token *t = preprocess2(
                vm, arg->uses == 1 ? arg->tok : copy_list(vm, arg->tok));
            t->at_bol    = tok->at_bol;
            t->has_space = tok->has_space;
            while (t->kind != TK_EOF) {
                Token *next = t->next;
                t->hideset  = NULL;
                cur = cur->next = arg_token(t);
                t               = next;
            }
            cc_token_release(vm, t, t);
            tok = tok->next;
            continue;
        }

        // Handle a non-macro token.
        cur = cur->next = copy_token(vm, tok);
        tok             = tok->next;
        continue;
    }

    cur->next = tok;
    return head.next;
}

// If tok is a macro, expand it and return true.
// Otherwise, do nothing and return false.
static bool expand_macro(VirtualMachine *vm, Token **rest, Token *tok) {
    if (hideset_contains(tok->hideset, tok->loc, tok->len))
        return false;

    Macro *m = find_macro(vm, tok);
    if (!m)
        return false;

    m->use_count++;
    if (m->by_cccc)
        mark_cccc_guarded_file(vm, cc_token_used_in(tok));

    // __has_*(...) called outside #if; a bare name stays an identifier.
    if (m->is_pp_operator) {
        int result;
        if (!eval_pp_operator(vm, rest, tok, &result))
            return false;
        Token *num     = new_num_token(vm, result, tok);
        num->next      = *rest;
        num->at_bol    = tok->at_bol;
        num->has_space = tok->has_space;
        *rest          = num;
        return true;
    }

    // Built-in dynamic macro application such as __LINE__
    if (m->handler) {
        *rest         = m->handler(vm, tok);
        (*rest)->next = tok->next;
        return true;
    }

    // Object-like macro application
    if (m->is_objlike) {
        Hideset *hs = hideset_union(vm, tok->hideset, new_hideset(vm, m->name));
        Token   *body = add_hideset(vm, m->body, hs);
        for (Token *t = body; t->kind != TK_EOF; t = t->next)
            t->origin = tok;
        bool   empty = body->kind == TK_EOF;
        Token *eof   = body;
        while (eof->kind != TK_EOF)
            eof = eof->next;
        *rest = append_owned(body, tok->next);
        cc_token_release(vm, eof, eof);
        // An empty expansion leaves tok->next as the head; it keeps its own
        // line-start state.
        if (!empty) {
            (*rest)->at_bol    = tok->at_bol;
            (*rest)->has_space = tok->has_space;
        }
        return true;
    }

    // If a funclike macro token is not followed by an argument list,
    // treat it as a normal identifier.
    if (!equal(tok->next, "("))
        return false;

    // Function-like macro application
    Token    *macro_token = tok;
    MacroArg *args = read_macro_args(vm, &tok, tok, m->params, m->va_args_name);
    Token    *rparen = tok;

    // Tokens that consist a func-like macro invocation may have different
    // hidesets, and if that's the case, it's not clear what the hideset
    // for the new tokens should be. We take the interesection of the
    // macro token and the closing parenthesis and use it as a new hideset
    // as explained in the Dave Prossor's algorithm.
    Hideset *hs =
        hideset_intersection(vm, macro_token->hideset, rparen->hideset);
    hs          = hideset_union(vm, hs, new_hideset(vm, m->name));

    Token *body = subst(vm, m->body, args, macro_token);
    for (Token *t = body; t->kind != TK_EOF; t = t->next)
        t->hideset = hideset_union(vm, t->hideset, hs);
    for (Token *t = body; t->kind != TK_EOF; t = t->next)
        if (!t->origin)
            t->origin = macro_token;
    *rest = append_owned(body, tok->next);
    if (body->kind != TK_EOF) {
        (*rest)->at_bol    = macro_token->at_bol;
        (*rest)->has_space = macro_token->has_space;
    }
    cc_token_release(vm, rparen, rparen);
    return true;
}

static bool file_exists(char *path) {
    struct stat st;
    return !stat(path, &st);
}

static char *format_relative_path(VirtualMachine *vm, const char *base_file,
                                  const char *filename) {
    char *slash = strrchr(base_file, '/');
    if (!slash)
        return arena_format(vm, "./%s", filename);
    return arena_format(vm, "%.*s/%s", (int)(slash - base_file), base_file,
                        filename);
}

// lexically join `dir` with `filename`, collapsing "." and ".."
// components as plain string operations -- no filesystem access, since an
// embedded header's synthetic "<embedded>/..." path never exists on disk
// for realpath()/stat() to resolve. Used only to chase a quoted #include's
// "../" spelling written inside an embedded header back down to the
// embedded-table key it should resolve to.
static char *lexical_path_join(VirtualMachine *vm, const char *dir,
                               const char *filename) {
    char *joined  = arena_format(vm, "%s/%s", dir, filename);
    char *scratch = arena_strdup(vm, joined);
    char *parts[64];
    int   n    = 0;
    char *save = NULL;
    for (char *part = strtok_r(scratch, "/", &save); part;
         part       = strtok_r(NULL, "/", &save)) {
        if (part[0] == '\0' || strcmp(part, ".") == 0)
            continue;
        if (strcmp(part, "..") == 0) {
            if (n > 0 && strcmp(parts[n - 1], "..") != 0)
                n--;               // pop a real component
            else if (n < 64)
                parts[n++] = part; // leading ".." (out of the joined root)
            continue;
        }
        if (n < 64)
            parts[n++] = part;
    }
    if (n == 0)
        return arena_strdup(vm, ".");
    char *out = arena_strdup(vm, parts[0]);
    for (int i = 1; i < n; i++)
        out = arena_format(vm, "%s/%s", out, parts[i]);
    return out;
}

// resolve a quoted #include written inside an EMBEDDED header
// (base_file spelled "<embedded>/some/path.h", the synthetic key
// embedded_header_key() gives such a header -- never a real path on disk).
// The ordinary current-file-relative branch always misses for these (the
// "<embedded>/..." prefix never exists as a real directory), which
// degrades every such include to a literal embedded-table lookup by its
// own spelling -- fine for "stdint.h" (a table key as written), but
// "../stddef.h" can never be one. Lexically resolve the include against the
// embedded header's own virtual directory instead, strip the "<embedded>/"
// prefix back off, and hand the remainder to get_std_header() the same way
// try_embedded_std_header() does. Returns NULL if base_file isn't an
// embedded header, or the normalized spelling isn't a known embedded
// header.
static char *resolve_embedded_relative_header(VirtualMachine *vm,
                                              const char *base_file,
                                              const char *filename) {
    static const char PREFIX[]   = "<embedded>/";
    size_t            prefix_len = sizeof(PREFIX) - 1;
    if (!base_file || strncmp(base_file, PREFIX, prefix_len) != 0)
        return NULL;
    const char *embedded_path = base_file + prefix_len;
    const char *slash = strrchr(embedded_path, '/');
    char *dir =
        slash ? arena_strndup(vm, embedded_path, (int)(slash - embedded_path))
              : arena_strdup(vm, "");
    char *joined = lexical_path_join(vm, dir, filename);
    if (get_std_header(joined))
        return joined;
    return NULL;
}

// Headers that must always resolve to CCCC's own copies because they are
// tightly coupled to the VM ABI or the compiler's type system.
//
// - stdarg.h / setjmp.h: va_list and jmp_buf have CCCC-VM-specific layouts;
//   the SDK copies use compiler builtins that do not match.
// - stdbool.h / stddef.h / stdint.h / inttypes.h: CCCC's versions are
//   authoritative for the built-in boolean and integer types it exposes.
// - complex.h: creal/cimag/CMPLX etc. lower to CCCC-specific __cccc_* builtins
//   rather than the real complex-argument-passing ABI a genuine SDK copy
//   expects, so a real SDK complex.h compiles but silently miscodegens.
// - stdatomic.h / stdckdint.h: atomic_load/atomic_store/ckd_add etc. lower to
//   CCCC-specific __builtin_atomic_*/__builtin_*_overflow VM builtins, not a
//   real hosted implementation, so a real SDK copy would silently miscodegen
//   the same way.
//
// These are never overridden even when --use-system-headers is active.
//
// not static -- src/core/serialize_type.c's type_layout_is_host_owned also
// needs this list, to exclude stdarg.h's va_list/setjmp.h's jmp_buf from
// a native build's general sizeof/_Alignof re-materialization. Those two
// deliberately use the opposite strategy from an ordinary from_include
// type (widen CCCC's own layout to cover every supported host's real one,
// so the *guest-folded* constant stays a safe upper bound on purpose --
// see their own docs/native.md entries) -- re-materializing the operator
// for them would defeat that, replacing the safe padded literal with
// whatever the real host's own (possibly smaller, via the header's own
// #include_next hand-off) va_list/jmp_buf size happens to be.
bool is_compiler_owned_header(const char *name) {
    static const char *owned[] = {
        "stdarg.h",   "setjmp.h",  "stdbool.h",   "stddef.h",    "stdint.h",
        "inttypes.h", "complex.h", "stdatomic.h", "stdckdint.h", NULL,
    };
    for (int i = 0; owned[i]; i++)
        if (!strcmp(name, owned[i]))
            return true;
    return false;
}

// standard headers whose CCCC copy is not merely *preferred* (like
// is_compiler_owned_header's ABI-coupled list above) but is the **only**
// implementation likely to exist at all on a typical host -- a C23/C11
// header some platforms haven't shipped yet (stdbit.h, stdckdint.h,
// threads.h, uchar.h), or a CCCC-specific extension header
// with no standard name to collide with in the first place.
// `a native build`/`-m`/`--lowered` auto-capture a plain #include and replay
// it verbatim into the generated C (see docs/headers.md) -- correct for a
// header the host is expected to have, but for one of these it produces an
// unresolvable "file not found" from the downstream compiler even though
// CCCC itself compiled the program fine. The PP_INCLUDE handler below marks
// such a header cccc-only (mark_cccc_only_file) the moment it resolves,
// reusing machinery wholesale: the replay is suppressed
// (cc_file_is_cccc_only, serialize_program.c's #include loop) and the header's
// own content is re-derived into the output instead (record_type_name's
// from_include check, parse.c; function_is_header_supplied,
// serialize_program.c) -- the same two mechanisms an include in a comptime
// block already gets. This is distinct from "owned": is_compiler_owned_header
// is neither necessary nor sufficient here (stdckdint.h is owned and
// header-only, so suppressing its replay alone is enough; stdbit.h is not owned
// but still needs this).
static bool is_cccc_supplied_only_header(const char *name) {
    static const char *cccc_only[] = {
        "stdbit.h",
        "stdckdint.h",
        "threads.h",
        "uchar.h",
        NULL,
    };
    for (int i = 0; cccc_only[i]; i++)
        if (!strcmp(name, cccc_only[i]))
            return true;
    return false;
}

// True if the file at `path` is CCCC's own bundled copy of `name`. A header
// found on disk under the same name (e.g. a user's own -I header) is a host
// header and must be replayed like any other.
static bool path_is_cccc_copy(const char *name, const char *path) {
    const char *own = get_std_header(name);
    if (!own || !path)
        return own != NULL;
    struct stat st;
    size_t      len = strlen(own);
    if (stat(path, &st) || (size_t)st.st_size != len)
        return false;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return false;
    char *buf  = malloc(len + 1);
    bool  same = buf && fread(buf, 1, len, fp) == len && !memcmp(buf, own, len);
    free(buf);
    fclose(fp);
    return same;
}

char *search_include_paths(VirtualMachine *vm, char *filename, int filename_len,
                           bool is_system) {
    if (filename[0] == '/')
        return filename;

    char *cached =
        hashmap_get2(&vm->compiler.include_cache, filename, filename_len);
    if (cached)
        return cached;

    bool is_std = get_std_header(filename) != NULL;
    // `owned` must NOT be gated on is_std: is_std reflects whatever
    // subset of headers happens to be in the embedded get_std_header table
    // (e.g. a near-empty stage0 seed table), but is_compiler_owned_header()
    // is a fixed, VM-ABI-driven list (stdarg.h, stdint.h, ...) that must
    // stay force-resolved to CCCC's own copies regardless of what the table
    // currently knows about.
    bool owned = is_compiler_owned_header(filename);

    // glibc's <tgmath.h> needs GCC 8+ and _Float128, which cccc lacks, so a
    // `-I /usr/include` never replaces cccc's own copy.
    bool own_first = !strcmp(filename, "tgmath.h");

    // For "..." includes the caller handles current-file-relative lookup and
    // this helper searches -I paths.
    for (int i = 0; !own_first && i < vm->compiler.include_paths.len; i++) {
        char *path =
            format("%s/%s", vm->compiler.include_paths.data[i], filename);
        if (file_exists(path)) {
            hashmap_put2(&vm->compiler.include_cache, filename, filename_len,
                         path);
            // A directory that holds cccc's own copy of a header is not
            // forwarded to the host compiler (cc_native_build).
            if (is_std && path_is_cccc_copy(filename, path))
                mark_cccc_bundled_include_dir(
                    vm, vm->compiler.include_paths.data[i]);
            return path;
        }
        free(path);
    }

    if (!owned && !is_std) {
        StringArray *after = &vm->compiler.after_include_paths;
        for (int i = 0; i < after->len; i++) {
            char *path = format("%s/%s", after->data[i], filename);
            if (file_exists(path)) {
                hashmap_put2(&vm->compiler.include_cache, filename,
                             filename_len, path);
                return path;
            }
            free(path);
        }
    }

    // CCCC's own bundled headers, on disk. This is a fallback only: the
    // PP_INCLUDE handler tries the embedded src/core/std_table.c table first,
    // which covers standard headers without touching the filesystem (see
    // docs/headers.md).
    if ((owned || is_std) && vm->compiler.builtin_include_dir) {
        char *path =
            format("%s/%s", vm->compiler.builtin_include_dir, filename);
        if (file_exists(path)) {
            hashmap_put2(&vm->compiler.include_cache, filename, filename_len,
                         path);
            return path;
        }
        free(path);
    }

    return NULL;
}

// cheap pre-parse scan deciding whether a file carries its own
// [[cccc::test]]/[[cccc::build]] (or __attribute__((test))/((build)))
// attribute. Deliberately a raw
// byte scan, not a real tokenize_file() pass -- calling tokenize_file() here
// would register a second File/input_files entry for the same path (it bumps
// vm->compiler.file_no as a side effect) ahead of the real per-TU
// cc_preprocess() call below. Skips // and /* */ comments and "..."/'...'
// string/char literals so a match only ever fires on real attribute syntax,
// never on a mention in a comment or diagnostic string.
//
// A name counts only in an attribute position: immediately preceded (modulo
// whitespace) by "cccc::", or by "((" whose own preceding identifier
// is "__attribute__". This deliberately does NOT match a bare `build`
// function definition -- see cc_scan_source_for_mode_attrs's caller for why
// (a bare identifier in ordinary code position is exactly the collision this
// scan exists to avoid triggering on).
typedef void (*AttrNameFn)(const char *name, size_t len, void *ud);

// Calls `fn` for each identifier in `path` that sits in attribute position
// (see above for what counts).
static void scan_source_attr_names(const char *path, AttrNameFn fn, void *ud) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    if (len <= 0) {
        fclose(f);
        return;
    }
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)len + 1);
    if (!buf) {
        fclose(f);
        return;
    }
    size_t got = fread(buf, 1, (size_t)len, f);
    fclose(f);
    buf[got]      = '\0';

    const char *p = buf;
    while (*p) {
        // Skip comments and string/char literals verbatim.
        if (p[0] == '/' && p[1] == '/') {
            p += 2;
            while (*p && *p != '\n')
                p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/'))
                p++;
            if (*p)
                p += 2;
            continue;
        }
        if (p[0] == '"' || p[0] == '\'') {
            char quote = *p++;
            // An unmatched quote ends with its line.
            while (*p && *p != quote && *p != '\n') {
                if (*p == '\\' && p[1])
                    p++;
                p++;
            }
            if (*p)
                p++;
            continue;
        }
        if (*p == '`') {
            size_t ticks = strspn(p, "`");
            for (p += ticks; *p && strspn(p, "`") < ticks; p++)
                ;
            p += strspn(p, "`");
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *start = p;
            while (isalnum((unsigned char)*p) || *p == '_')
                p++;

            // Look backward (skipping whitespace) for "::" preceded by
            // "cccc", or "((" preceded by "__attribute__".
            const char *q = start;
            while (q > buf && isspace((unsigned char)q[-1]))
                q--;
            bool in_attr_pos = q > buf && q[-1] == '@';
            if (q - buf >= 2 && q[-1] == ':' && q[-2] == ':') {
                const char *r = q - 2;
                while (r > buf && isspace((unsigned char)r[-1]))
                    r--;
                if (r - buf >= 4 && !strncmp(r - 4, "cccc", 4))
                    in_attr_pos = true;
            } else if (q - buf >= 2 && q[-1] == '(' && q[-2] == '(') {
                const char *r = q - 2;
                while (r > buf && isspace((unsigned char)r[-1]))
                    r--;
                if (r - buf >= 13 && !strncmp(r - 13, "__attribute__", 13))
                    in_attr_pos = true;
            }
            if (in_attr_pos)
                fn(start, (size_t)(p - start), ud);
            continue;
        }
        p++;
    }

    free(buf);
}

typedef struct {
    bool *wants_test;
    bool *wants_build;
} ModeScan;

static void mode_attr_name(const char *name, size_t len, void *ud) {
    ModeScan      *scan   = ud;
    const AttrDef *def    = lookup_attr(name, len);
    AttrMarker     marker = def ? def->marker : ATTR_MARK_NONE;
    if (marker == ATTR_MARK_TEST || marker == ATTR_MARK_TEST_SETUP ||
        marker == ATTR_MARK_TEST_TEARDOWN)
        *scan->wants_test = true;
    if (marker == ATTR_MARK_BUILD)
        *scan->wants_build = true;
}

void cc_scan_source_for_mode_attrs(const char *path, bool *wants_test,
                                   bool *wants_build) {
    *wants_test   = false;
    *wants_build  = false;
    ModeScan scan = {wants_test, wants_build};
    scan_source_attr_names(path, mode_attr_name, &scan);
}

// Searches include_paths from index `start`, for #include_next.
static char *search_include_next(VirtualMachine *vm, char *filename,
                                 int start) {
    for (int i = start; i < vm->compiler.include_paths.len; i++) {
        char *path = arena_format(vm, "%s/%s",
                                  vm->compiler.include_paths.data[i], filename);
        if (file_exists(path))
            return path;
    }
    return NULL;
}

// Index just past the search directory `path` was found in for `filename`,
// or 0 if it was not found through the search paths.
static int include_next_start_for(VirtualMachine *vm, const char *path,
                                  const char *filename) {
    size_t plen = strlen(path), flen = strlen(filename);
    int    npaths = vm->compiler.include_paths.len;

    if (plen > flen + 1 && !strcmp(path + plen - flen, filename) &&
        path[plen - flen - 1] == '/') {
        size_t dlen = plen - flen - 1;
        for (int i = 0; i < npaths; i++) {
            const char *d = vm->compiler.include_paths.data[i];
            if (strlen(d) == dlen && !strncmp(d, path, dlen))
                return i + 1;
        }
    }
    return 0;
}

// Read an #include argument.
static char *read_include_filename(VirtualMachine *vm, Token **rest, Token *tok,
                                   bool *is_dquote, int *out_len) {
    // Pattern 1: #include "foo.h" or __has_embed("foo")
    if (tok->kind == TK_STR) {
        // A double-quoted filename for #include is a special kind of
        // token, and we don't want to interpret any escape sequences in it.
        // For example, "\f" in "C:\foo" is not a formfeed character but
        // just two non-control characters, backslash and f.
        // So we don't want to use token->str.
        *is_dquote = true;
        *rest      = tok->next;
        if (out_len)
            *out_len = tok->len - 2;
        return arena_strndup(vm, tok->loc + 1, tok->len - 2);
    }

    // Pattern 2: #include <foo.h> or __has_embed(<foo>)
    if (equal(tok, "<")) {
        // Reconstruct a filename from a sequence of tokens between
        // "<" and ">".
        Token *start = tok;

        // Find closing ">".
        for (; !equal(tok, ">"); tok = tok->next)
            if (tok->at_bol || tok->kind == TK_EOF)
                error_tok(vm, tok, "expected '>' after include filename");

        *is_dquote = false;
        *rest      = tok->next;
        return join_tokens(vm, start->next, tok, out_len);
    }

    // Pattern 3: #include FOO
    // In this case FOO must be macro-expanded to either
    // a single string token or a sequence of "<" ... ">".
    if (tok->kind == TK_IDENT) {
        Token *tok2 = preprocess2(vm, copy_line(vm, rest, tok));
        return read_include_filename(vm, &tok2, tok2, is_dquote, out_len);
    }

    error_tok(vm, tok, "expected a filename for include directive");
    return NULL;
}

// Detect the following "include guard" pattern.
//
//   #ifndef FOO_H
//   #define FOO_H
//   ...
//   #endif
static char *detect_include_guard(VirtualMachine *vm, Token *tok) {
    // Detect the first two lines.
    if (!is_hash(tok) || !equal(tok->next, "ifndef"))
        return NULL;
    tok = tok->next->next;

    if (tok->kind != TK_IDENT)
        return NULL;

    char *macro = arena_strndup(vm, tok->loc, tok->len);
    tok         = tok->next;

    if (!is_hash(tok) || !equal(tok->next, "define") ||
        !equal(tok->next->next, macro))
        return NULL;

    // Walk to the #endif closing the opening #ifndef; it must end the file.
    while (tok->kind != TK_EOF) {
        if (!is_hash(tok)) {
            tok = tok->next;
            continue;
        }

        if (equal(tok->next, "if") || equal(tok->next, "ifdef") ||
            equal(tok->next, "ifndef"))
            tok = skip_cond_incl2(vm, tok->next->next, 0);
        else if (equal(tok->next, "endif"))
            return tok->next->next->kind == TK_EOF ? macro : NULL;
        else if (equal(tok->next, "else") || equal(tok->next, "elif") ||
                 equal(tok->next, "elifdef") || equal(tok->next, "elifndef"))
            return NULL;
        else
            tok = tok->next;
    }
    return NULL;
}

// Register stdlib functions for a specific header
// Called automatically when a standard header is #include'd
static void register_stdlib_for_header(VirtualMachine *vm,
                                       const char     *header_name) {
    if (hashmap_get(&vm->compiler.included_headers, header_name))
        return;
    hashmap_put(&vm->compiler.included_headers, header_name, (void *)1);

    const char *fn_name = get_stdlib_reg_fn_name(header_name);
    if (!fn_name)
        return;

    static const struct {
        const char *name;
        void (*fn)(VirtualMachine *);
    } fns[] = {
        {"register_complex_functions", register_complex_functions},
        {"register_ctype_functions", register_ctype_functions},
        {"register_fenv_functions", register_fenv_functions},
        {"register_locale_functions", register_locale_functions},
        {"register_math_functions", register_math_functions},
        {"register_errno_functions", register_errno_functions},
        {"register_threads_functions", register_threads_functions},
        {"register_signal_functions", register_signal_functions},
        {"register_stdio_functions", register_stdio_functions},
        {"register_stdlib_functions", register_stdlib_functions},
        {"register_string_functions", register_string_functions},
        {"register_time_functions", register_time_functions},
        {"register_wide_functions", register_wide_functions},
    };
    for (int i = 0; i < (int)(sizeof(fns) / sizeof(fns[0])); i++) {
        if (strcmp(fn_name, fns[i].name) == 0) {
            vm->compiler.registering_stdlib++;
            fns[i].fn(vm);
            vm->compiler.registering_stdlib--;
            return;
        }
    }
}

// A path string can name the same physical header under several spellings
// in a single TU: e.g. src/cccc/macros.c includes both "./internal.h" (resolved
// against its own dir -> "src/./internal.h") and "./parse_internal.h",
// whose own `// "src/././internal.h". Two different strings, one file. A real host cc
// doesn't hit this because its own path keys (`#pragma once`, include
// guards) are inode/realpath-based. Canonicalize the same way
// files_are_same (serialize_program.c) does: realpath when it
// resolves, the literal string otherwise (synthetic/embedded paths such as
// "<embedded>/foo.h" have no file on disk and are already self-
// consistent). Must be applied on *every* get and put of a map keyed this
// way or the two sides drift -- originally written for the `#pragma once` /
// include-guard maps below, and reused by for
// vm->compiler.emit_include_paths / SerializeContext.captured_paths
// (serialize_type.c/serialize_program.c), which have the identical
// two-spellings-one-file hazard: `path_is_captured()`'s plain strcmp()
// against an un-canonicalized key let one TU's replayed #include register
// under a spelling the other TU's check never matched, so the same header
// got replayed twice under --lowered ("typedef redefinition").
static unsigned g_cwd_epoch;

void cc_cwd_changed(void) {
    __atomic_add_fetch(&g_cwd_epoch, 1, __ATOMIC_RELAXED);
}

// Only successes are memoized: a path that fails to resolve may be created
// later.
const char *cc_canonical_path_key(VirtualMachine *vm, const char *path) {
    if (!path)
        return path;
    unsigned epoch = __atomic_load_n(&g_cwd_epoch, __ATOMIC_RELAXED);
    if (vm->compiler.canon_path_epoch != epoch) {
        hashmap_deinit(&vm->compiler.canon_path_memo);
        vm->compiler.canon_path_epoch = epoch;
    }
    const char *key = hashmap_get(&vm->compiler.canon_path_memo, path);
    if (key)
        return key;
    char resolved[PATH_MAX];
    if (!realpath(path, resolved))
        return path;
    key = arena_strdup(vm, resolved);
    hashmap_put(&vm->compiler.canon_path_memo, path, (void *)key);
    return key;
}

static const char *pragma_once_key(VirtualMachine *vm, const char *path) {
    return cc_canonical_path_key(vm, path);
}

static void dep_free(HashMap *set) {
    if (set) {
        hashmap_deinit(set);
        free(set);
    }
}

static int dep_free_iter(char *key, int keylen, void *val, void *user_data) {
    (void)key;
    (void)keylen;
    (void)user_data;
    dep_free(val);
    return 0;
}

void cc_deps_free_all(VirtualMachine *vm) {
    hashmap_foreach(&vm->compiler.deps.tu_deps, dep_free_iter, NULL);
    hashmap_deinit(&vm->compiler.deps.tu_deps);
    hashmap_deinit(&vm->compiler.deps.tu_inputs);
    cc_deps_commit(vm);
    dep_free(vm->compiler.deps.dep_set);
    vm->compiler.deps.dep_set = NULL;
}

// Drops the set the latest install replaced; the new one stays.
void cc_deps_commit(VirtualMachine *vm) {
    dep_free(vm->compiler.deps.dep_replaced);
    vm->compiler.deps.dep_replaced = NULL;
}

// Puts the replaced set back and drops the one installed over it.
void cc_deps_rollback(VirtualMachine *vm, const char *root) {
    HashMap *nw = hashmap_get(&vm->compiler.deps.tu_deps, root);
    if (vm->compiler.deps.dep_replaced)
        hashmap_put(&vm->compiler.deps.tu_deps, root, vm->compiler.deps.dep_replaced);
    else
        hashmap_delete(&vm->compiler.deps.tu_deps, root);
    vm->compiler.deps.dep_replaced = NULL;
    dep_free(nw);
    cc_deps_commit(vm);
}

// Leaves a preprocess that was cut short by an error: its half-built set is
// dropped and the enclosing one (if any) is current again.
void cc_deps_abort(VirtualMachine *vm, HashMap *outer) {
    if (vm->compiler.deps.dep_set != outer)
        dep_free(vm->compiler.deps.dep_set);
    vm->compiler.deps.dep_set = outer;
}

static void dep_record(VirtualMachine *vm, const char *path) {
    char resolved[PATH_MAX];
    if (vm->compiler.deps.dep_set && realpath(path, resolved))
        hashmap_put(vm->compiler.deps.dep_set, resolved, (void *)1);
}

// Starts the set for a root file; returns the set it interrupts.
HashMap *cc_deps_begin(VirtualMachine *vm, const char *root) {
    HashMap *outer       = vm->compiler.deps.dep_set;
    vm->compiler.deps.dep_set = calloc(1, sizeof(HashMap));
    if (root)
        dep_record(vm, root);
    return outer;
}

typedef struct {
    VirtualMachine *vm;
    HashMap        *read;
    int             input;
} ComptimeDeps;

static int add_dep_iter(char *key, int keylen, void *val, void *data) {
    hashmap_put2(data, key, keylen, val);
    return 0;
}

static int add_root_deps_iter(char *key, int keylen, void *val, void *data) {
    ComptimeDeps  *d     = data;
    ComptimeQueue *q     = &d->vm->compiler.comptime_pending_includes;
    int            input = (int)(intptr_t)val - 1;
    for (int i = 0; i < q->len; i++) {
        if (q->data[i].input != input || q->data[i].kind != CC_QUEUED_TEXT ||
            strncmp(q->data[i].text, "#include", 8))
            continue;
        HashMap *set = hashmap_get2(&d->vm->compiler.deps.tu_deps, key, keylen);
        if (set)
            hashmap_foreach(d->read, add_dep_iter, set);
        break;
    }
    return 0;
}

// Ends the set the comptime pass filled: the program is shared, so what it read
// counts for every input that queued an include.
void cc_deps_add_comptime(VirtualMachine *vm, HashMap *outer) {
    ComptimeDeps d = {vm, vm->compiler.deps.dep_set, 0};
    vm->compiler.deps.dep_set = outer;
    if (d.read)
        hashmap_foreach(&vm->compiler.deps.tu_inputs, add_root_deps_iter, &d);
    // A file the REPL is loading.
    if (d.read && outer)
        hashmap_foreach(d.read, add_dep_iter, outer);
    dep_free(d.read);
}

// Files the root read become its entry in tu_deps.
void cc_deps_install(VirtualMachine *vm, const char *root, HashMap *outer) {
    HashMap *set         = vm->compiler.deps.dep_set;
    vm->compiler.deps.dep_set = outer;
    char key[PATH_MAX];
    if (!realpath(root, key)) {
        dep_free(set);
        return;
    }
    cc_deps_commit(vm);
    vm->compiler.deps.dep_replaced = hashmap_get(&vm->compiler.deps.tu_deps, key);
    hashmap_put(&vm->compiler.deps.tu_deps, key, set);
    StringArray *roots = &vm->compiler.deps.tu_roots;
    for (int i = 0; i < roots->len; i++)
        if (!strcmp(roots->data[i], key))
            return;
    arena_strarray_push(vm, roots, arena_strdup(vm, key));
}

static Token *include_file(VirtualMachine *vm, Token *tok, char *path,
                           Token *filename_tok, const char *include_name,
                           bool is_system) {
    // Before the #pragma once / guard exits: a header an earlier root already
    // pulled in still belongs to this one.
    if (!is_system)
        dep_record(vm, path);
    const char *once_key = pragma_once_key(vm, path);

    // Check for "#pragma once"
    if (hashmap_get(&vm->compiler.pragma_once, once_key))
        return tok;

    // If we read the same file before, and if the file was guarded
    // by the usual #ifndef ... #endif pattern, we may be able to
    // skip the file without opening it.
    char *guard_name = hashmap_get(&vm->compiler.include_guards, once_key);
    if (guard_name && hashmap_get(&vm->compiler.macros, guard_name))
        return tok;

    Token *tok2 = tokenize_file(vm, path, false);
    // A header of cccc's own comes with the engine.
    if (!tok2 && !strncmp(path, "cccc/", 5))
        need_comptime(vm, filename_tok);
    if (!tok2)
        error_tok(vm, filename_tok, "%s: cannot open file: %s", path,
                  strerror(errno));
    if (is_system && tok2->file && !tok2->file->is_cccc_api)
        tok2->file->is_system_header = true;
    if (tok2->file)
        tok2->file->included_by = filename_tok->file;
    if (tok2->file)
        tok2->file->include_next_start =
            include_next_start_for(vm, path, include_name);

    // Register stdlib functions for standard headers (header-based lazy
    // loading)
    register_stdlib_for_header(vm, include_name);

    guard_name = detect_include_guard(vm, tok2);
    if (guard_name) {
        hashmap_put(&vm->compiler.include_guards, once_key, guard_name);
        hashmap_put(&vm->compiler.guard_macros, guard_name, (void *)1);
    }

    return splice_fresh(tok2, tok);
}


// The embedded table also carries the tool's comptime headers under their
// public `cccc/...` names: `#include <cccc/reflection.h>` resolves from disk
// first, then from this table. An ordinary `#include <reflection.h>` must keep
// failing (see test_builtin_reflection_header_unavailable.c).

// the embedded src/core/std_table.c table's fallback for a standard
// header not found on disk (foreign CWD with no ./include alongside the cccc
// binary, or a copied binary with no repo at all). Only tried once
// search_include_paths() has already come up empty (both the -I search and the
// on-disk builtin_include_dir fallback), so an on-disk copy always wins when
// one is reachable. Returns NULL for anything not a known *public* standard
// header.
static const char *try_embedded_std_header(VirtualMachine *vm,
                                           char          *filename) {
    if (get_private_header(filename) && !cc_name_is_cccc_header(filename))
        return NULL;
    const char *src = get_std_header(filename);
    if (!src)
        return NULL;
    return src;
}

// the synthetic path an embedded standard header (served from the
// src/core/std_table.c table, no real file on disk) is keyed and recorded under
// -- shared between include_embedded_header()'s own #pragma once/include-guard
// bookkeeping and the PP_INCLUDE handler's emit_include_paths registration,
// so the two can't drift apart. Also what TypeName.file_path ends up
// holding for a type declared in such a header (record_type_name, parse.c),
// confirmed empirically against this exact string.
static char *embedded_header_key(VirtualMachine *vm, const char *filename) {
    return arena_format(vm, "<embedded>/%s", filename);
}

// Splice an embedded standard header's tokens into the include stream.
// Mirrors include_file()'s #pragma once / include-guard bookkeeping, keyed
// by a synthetic "<embedded>/name" string since there is no real path on
// disk to key on.
static Token *include_embedded_header(VirtualMachine *vm, Token *tok,
                                      char *filename, const char *src,
                                      Token *filename_tok) {
    char       *key      = embedded_header_key(vm, filename);
    const char *once_key = pragma_once_key(vm, key);

    if (hashmap_get(&vm->compiler.pragma_once, once_key))
        return tok;

    char *guard_name = hashmap_get(&vm->compiler.include_guards, once_key);
    if (guard_name && hashmap_get(&vm->compiler.macros, guard_name))
        return tok;

    Token *tok2 = tokenize_string(vm, key, src);
    if (!tok2)
        error_tok(vm, filename_tok, "%s: cannot tokenize embedded header",
                  filename);
    if (tok2->file && !tok2->file->is_cccc_api)
        tok2->file->is_system_header = true;
    if (tok2->file)
        tok2->file->included_by = filename_tok->file;

    register_stdlib_for_header(vm, filename);

    guard_name = detect_include_guard(vm, tok2);
    if (guard_name) {
        hashmap_put(&vm->compiler.include_guards, once_key, guard_name);
        hashmap_put(&vm->compiler.guard_macros, guard_name, (void *)1);
    }

    return splice_fresh(tok2, tok);
}

// Read #line arguments
static void read_line_marker(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    // Read as an `#if` is: an open comptime block does not take the tokens.
    vm->compiler.pp_const_expr_depth++;
    tok = preprocess2(vm, copy_line(vm, rest, tok));
    vm->compiler.pp_const_expr_depth--;
    cc_finish_pp_tokens(vm, tok);

    if (tok->kind != TK_NUM || tok_lit(tok)->ty->kind != TY_INT)
        error_tok(vm, tok, "invalid line marker");
    // The number names the line after the directive.
    start->file->line_delta = tok_lit(tok)->val - start->line_no - 1;

    tok                     = tok->next;
    if (tok->kind != TK_EOF) {
        if (tok->kind != TK_STR)
            error_tok(vm, tok, "filename expected");
        start->file->display_name = tok_lit(tok)->str;
    }

    LineMarker *m = arena_alloc(&vm->compiler.parser_arena, sizeof(*m));
    *m = (LineMarker){start->line_no, start->file->line_delta,
                      start->file->display_name, start->file->markers};
    start->file->markers = m;
}

// Read a token sequence for #embed parameters (prefix, suffix, if_empty)
// Similar to read_macro_arg_one but simplified for #embed use case
static Token *read_embed_parameter(VirtualMachine *vm, Token **rest,
                                   Token *tok) {
    Token  head  = {};
    Token *cur   = &head;
    int    level = 0;

    for (;;) {
        if (level == 0 && equal(tok, ")"))
            break;

        if (tok->kind == TK_EOF)
            error_tok(vm, tok,
                      "premature end of input in #embed parameter list");

        if (equal(tok, "("))
            level++;
        else if (equal(tok, ")"))
            level--;

        cur = cur->next = copy_token(vm, tok);
        tok             = tok->next;
    }

    *rest = tok;
    return head.next; // NULL if empty parameter
}

static long eval_embed_limit_expr(VirtualMachine *vm, Token *start, Token *expr,
                                  Token *end) {
    if (!expr)
        error_tok(vm, start, "no expression");

    Token  head = {};
    Token *cur  = &head;

    for (Token *t = expr; t; t = t->next)
        cur = cur->next = copy_token(vm, t);
    cur->next = new_eof(vm, end);

    expr      = preprocess2(vm, head.next);
    if (expr->kind == TK_EOF)
        error_tok(vm, start, "no expression");

    convert_pp_tokens(vm, expr);

    Token *rest;
    long   val = pp_const_expr(vm, &rest, expr);
    if (rest->kind != TK_EOF)
        error_tok(vm, rest, "extra tokens after #if expression");
    return val;
}

// Main #embed directive handler
static Token *handle_embed_directive(VirtualMachine *vm, Token *tok,
                                     Token *directive_start, bool is_inline) {
    // Parse filename (quoted string or <angle brackets>)
    bool  is_dquote;
    int   filename_len;
    char *filename;

    if (tok->kind == TK_STR) {
        // Pattern: #embed "foo.bin"
        is_dquote    = true;
        filename_len = tok->len - 2;
        filename     = arena_strndup(vm, tok->loc + 1, tok->len - 2);
        tok          = tok->next;
    } else if (equal(tok, "<")) {
        // Pattern: #embed <foo.bin>
        tok = tok->next;

        // Find closing ">"
        Token *end = tok;
        while (!equal(end, ">")) {
            if (end->at_bol || end->kind == TK_EOF)
                error_tok(vm, end, "expected '>' after #embed filename");
            end = end->next;
        }

        is_dquote = false;
        filename  = join_tokens(vm, tok, end, &filename_len);
        tok       = end->next;
    } else {
        error_tok(vm, tok, "expected a filename for #embed");
        return tok;
    }

    // Parse optional parameters
    long   limit           = -1; // -1 means no limit
    bool   has_limit       = false;
    Token *prefix_tokens   = NULL;
    Token *suffix_tokens   = NULL;
    Token *if_empty_tokens = NULL;

    // Parse parameters in any order
    while (equal(tok, "limit") || equal(tok, "__limit__") ||
           equal(tok, "prefix") || equal(tok, "__prefix__") ||
           equal(tok, "suffix") || equal(tok, "__suffix__") ||
           equal(tok, "if_empty") || equal(tok, "__if_empty__")) {

        if (equal(tok, "limit") || equal(tok, "__limit__")) {
            has_limit    = true;
            Token *start = tok;
            tok          = skip(vm, tok->next, "(");
            Token *expr  = read_embed_parameter(vm, &tok, tok);
            limit        = eval_embed_limit_expr(vm, start, expr, tok);
            tok          = skip(vm, tok, ")");

            if (limit < 0)
                error_tok(vm, start, "limit must be non-negative");
        } else if (equal(tok, "prefix") || equal(tok, "__prefix__")) {
            tok           = skip(vm, tok->next, "(");
            prefix_tokens = read_embed_parameter(vm, &tok, tok);
            tok           = skip(vm, tok, ")");
        } else if (equal(tok, "suffix") || equal(tok, "__suffix__")) {
            tok           = skip(vm, tok->next, "(");
            suffix_tokens = read_embed_parameter(vm, &tok, tok);
            tok           = skip(vm, tok, ")");
        } else if (equal(tok, "if_empty") || equal(tok, "__if_empty__")) {
            tok             = skip(vm, tok->next, "(");
            if_empty_tokens = read_embed_parameter(vm, &tok, tok);
            tok             = skip(vm, tok, ")");
        }
    }

    // Skip to next line (check for extraneous tokens)
    if (!is_inline)
        tok = skip_line(vm, tok);

    // Resolve file path
    char *path = NULL;

    if (include_claimed(vm, filename)) {
        // Embedded from the resolved copy; limit/prefix/suffix/if_empty
        // apply to its bytes exactly as they do for local files.
        char  why[512];
        char *cache_path = include_resolve(vm, filename, why, sizeof why);
        if (!cache_path)
            error_tok(vm, directive_start, "%s", why);
        // Track URL -> cache path mapping for error reporting
        hashmap_put(&vm->compiler.url_to_path, cache_path, (void *)filename);
        path = cache_path;
    } else if (filename[0] == '/') {
        // Absolute path
        path = filename;
    } else if (is_dquote) {
        // Try relative to current file first
        char *relative_path =
            format_relative_path(vm, directive_start->file->name, filename);
        if (file_exists(relative_path)) {
            path = relative_path;
        }
    }

    // Search include paths if not found
    if (!path) {
        path = search_include_paths(vm, filename, filename_len, !is_dquote);
    }

    if (!path || !file_exists(path)) {
        error_tok(vm, directive_start, "file not found: %s", filename);
    }

    // Read binary file
    size_t         file_size;
    unsigned char *data = read_binary_file(vm, path, &file_size);

    if (!data) {
        error_tok(vm, directive_start, "failed to read file: %s", path);
    }

    // Apply limit parameter
    size_t embed_size = file_size;
    if (has_limit && file_size > (size_t)limit) {
        embed_size = (size_t)limit;
    }

    // Check against configured limits
    if (embed_size >= vm->compiler.embed_limit) {
        if (vm->compiler.embed_hard_error) {
            error_tok(vm, directive_start,
                      "embedding large file exceeds limit: %s (%zu bytes, "
                      "limit: %zu bytes)",
                      path, embed_size, vm->compiler.embed_limit);
        } else {
            warn_tok(vm, directive_start, CCCC_WARN_LARGE_FILE_EMBED,
                     "embedding large file: %s (%zu bytes)", path, embed_size);
        }
    }
    if (embed_size >= vm->compiler.embed_hard_limit) {
        if (vm->compiler.embed_hard_error) {
            error_tok(vm, directive_start,
                      "embedding very large file exceeds limit: %s (%zu bytes, "
                      "limit: %zu bytes)",
                      path, embed_size, vm->compiler.embed_hard_limit);
        } else {
            warn_tok(vm, directive_start, CCCC_WARN_LARGE_FILE_EMBED,
                     "embedding very large file: %s (%zu bytes)", path,
                     embed_size);
        }
    }

    // Generate token sequence with parameter support
    Token *embed_tokens = generate_embed_tokens_with_params(
        vm, data, embed_size, prefix_tokens, suffix_tokens, if_empty_tokens,
        directive_start);

    // Link to rest of token stream
    if (embed_tokens) {
        Token *last = embed_tokens;
        while (last->next)
            last = last->next;
        last->next = tok;
        return embed_tokens;
    }

    return tok;
}

typedef enum {
    PP_NONE = 0,
    PP_IF,
    PP_IFDEF,
    PP_IFNDEF,
    PP_ELIF,
    PP_ELIFDEF,
    PP_ELIFNDEF,
    PP_ELSE,
    PP_ENDIF,
    PP_INCLUDE,
    PP_INCLUDE_NEXT,
    PP_DEFINE,
    PP_UNDEF,
    PP_LINE,
    PP_PRAGMA,
    PP_EMBED,
    PP_ERROR,
    PP_WARNING,
} PPDir;

static PPDir pp_directive(Token *tok) {
    const char *s = tok->loc;
    switch (tok->len) {
        case 2:
            if (s[0] == 'i' && s[1] == 'f')
                return PP_IF;
            break;
        case 4:
            switch (s[0]) {
                case 'e':
                    if (s[1] == 'l') {
                        if (s[2] == 'i' && s[3] == 'f')
                            return PP_ELIF;
                        if (s[2] == 's' && s[3] == 'e')
                            return PP_ELSE;
                    }
                    break;
                case 'l':
                    if (s[1] == 'i' && s[2] == 'n' && s[3] == 'e')
                        return PP_LINE;
                    break;
            }
            break;
        case 5:
            switch (s[0]) {
                case 'e':
                    switch (s[1]) {
                        case 'm':
                            if (memcmp(s + 2, "bed", 3) == 0)
                                return PP_EMBED;
                            break;
                        case 'n':
                            if (memcmp(s + 2, "dif", 3) == 0)
                                return PP_ENDIF;
                            break;
                        case 'r':
                            if (memcmp(s + 2, "ror", 3) == 0)
                                return PP_ERROR;
                            break;
                    }
                    break;
                case 'i':
                    if (memcmp(s + 1, "fdef", 4) == 0)
                        return PP_IFDEF;
                    break;
                case 'u':
                    if (memcmp(s + 1, "ndef", 4) == 0)
                        return PP_UNDEF;
                    break;
            }
            break;
        case 6:
            switch (s[0]) {
                case 'd':
                    if (memcmp(s + 1, "efine", 5) == 0)
                        return PP_DEFINE;
                    break;
                case 'i':
                    if (memcmp(s + 1, "fndef", 5) == 0)
                        return PP_IFNDEF;
                    break;
                case 'p':
                    if (memcmp(s + 1, "ragma", 5) == 0)
                        return PP_PRAGMA;
                    break;
            }
            break;
        case 7:
            switch (s[0]) {
                case 'e':
                    if (memcmp(s + 1, "lifdef", 6) == 0)
                        return PP_ELIFDEF;
                    break;
                case 'i':
                    if (memcmp(s + 1, "nclude", 6) == 0)
                        return PP_INCLUDE;
                    break;
                case 'w':
                    if (memcmp(s + 1, "arning", 6) == 0)
                        return PP_WARNING;
                    break;
            }
            break;
        case 8:
            if (memcmp(s, "elifndef", 8) == 0)
                return PP_ELIFNDEF;
            break;
        case 12:
            if (memcmp(s, "include_next", 12) == 0)
                return PP_INCLUDE_NEXT;
            break;
    }
    return PP_NONE;
}

// Whether a line of the group that the conditional directive `tok` opens names
// cccc.
static bool group_names_cccc(VirtualMachine *vm, Token *tok) {
    if (line_names_cccc(vm, tok->next))
        return true;
    int depth = 0;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next) {
        if (!is_hash(t))
            continue;
        switch (pp_directive(t->next)) {
            case PP_IF:
            case PP_IFDEF:
            case PP_IFNDEF:
                depth++;
                break;
            case PP_ENDIF:
                if (depth-- == 0)
                    return false;
                break;
            case PP_ELIF:
            case PP_ELIFDEF:
            case PP_ELIFNDEF:
                if (depth == 0 && line_names_cccc(vm, t->next->next))
                    return true;
                break;
            default:
                break;
        }
    }
    return false;
}

// Whether --emit=lowered leaves out the conditional directive `tok`. The
// branch not taken is not recorded, so the lines of the other one stand alone.
static bool settles_conditional(VirtualMachine *vm, Token *tok) {
    if (!vm->compiler.emit_generated_only ||
        !cc_file_is_command_line_input(vm, tok->file->name))
        return false;
    switch (pp_directive(tok)) {
        case PP_IF:
        case PP_IFDEF:
        case PP_IFNDEF:
            return group_names_cccc(vm, tok);
        case PP_ELIF:
        case PP_ELIFDEF:
        case PP_ELIFNDEF:
        case PP_ELSE:
        case PP_ENDIF:
            return vm->compiler.cond_incl && vm->compiler.cond_incl->settled;
        default:
            return false;
    }
}

// The attribute `__name` / `__name__` is a keyword spelling of, or NULL.
static const char *cccc_keyword_alias_name(Token *tok) {
    if (tok->kind != TK_IDENT || tok->len < 4 || tok->loc[0] != '_' ||
        tok->loc[1] != '_')
        return NULL;
    const char *name = tok->loc + 2;
    size_t      len  = (size_t)tok->len - 2;
    if (len > 2 && name[len - 1] == '_' && name[len - 2] == '_')
        len -= 2;
    const AttrDef *def = lookup_attr(name, len);
    return def && (def->flags & ATTR_KEYWORD_ALIAS) ? def->name : NULL;
}

// Tokens for `text`, standing at `at` and ending before `next`.
static Token *shorthand_tokens(VirtualMachine *vm, Token *at, const char *text,
                               Token *next) {
    Token *toks = tokenize(
        vm, new_file(vm, at->file->name, at->file->file_no, (char *)text));
    toks->at_bol    = false;
    toks->has_space = false;
    Token *t        = toks;
    for (;; t = t->next) {
        t->line_no                      = at->line_no;
        tok_rare_mut(vm, t)->src_site = at;
        if (t->next->kind == TK_EOF)
            break;
    }
    t->next = next;
    return toks;
}

static bool is_attr_word(Token *tok) {
    return tok->kind == TK_IDENT || tok->kind == TK_KEYWORD;
}

// `@name` is `[[name]]` for a C23 standard attribute and `[[cccc::name]]`
// otherwise; `@ns::name` is `[[ns::name]]`. Arguments carry over.
static bool try_rewrite_at_attr(VirtualMachine *vm, Token **tok_ptr) {
    Token *at = *tok_ptr;
    if (!equal(at, "@"))
        return false;
    Token *first = at->next;
    if (!is_attr_word(first) || first->at_bol)
        error_tok(vm, at, "expected an attribute name after '@'");

    Token *name = first, *colons = first->next;
    if (equal(colons, "::") && is_attr_word(colons->next))
        name = colons->next;
    else if (equal(colons, ":") && equal(colons->next, ":") &&
             is_attr_word(colons->next->next))
        name = colons->next->next;

    Token *last = name;
    if (equal(name->next, "(")) {
        int depth = 0;
        for (last = name->next;; last = last->next) {
            if (last->kind == TK_EOF)
                error_tok(vm, at, "unterminated '@' attribute arguments");
            if (equal(last, "("))
                depth++;
            else if (equal(last, ")") && --depth == 0)
                break;
        }
    }
    Token *after = last->next;
    if (equal(after, "#") && !after->at_bol)
        error_tok(vm, at,
                  "'@' cannot mark a directive; use a '#pragma cccc' block");

    const AttrDef *def    = lookup_attr(name->loc, name->len);
    bool           bare   = name == first;
    bool           std    = bare && def && def->cat == ATTR_STD;
    Token         *open   = shorthand_tokens(
        vm, at, !bare || std ? "[[" : "[[cccc::", first);
    open->at_bol    = at->at_bol;
    open->has_space = at->has_space;
    // A run of them is rewritten at once: the definition scan reads them all.
    Token *next = after;
    if (equal(next, "@"))
        try_rewrite_at_attr(vm, &next);
    // Copies: a captured body can be preprocessed again.
    Token *tail = open;
    while (tail->next != first)
        tail = tail->next;
    for (Token *t = first; t != after; t = t->next) {
        tail = tail->next = copy_token(vm, t);
        if (t == first)
            tail->has_space = false;
    }
    tail->next = shorthand_tokens(vm, at, "]]", next);
    // The host compiler cannot read the spelling in a replayed file.
    cc_mark_cccc_only_file(vm, cc_token_used_in(at)->name);
    *tok_ptr = open;
    return true;
}

// `[[cccc::packed]]` and other compilers' attributes in cccc's spelling, which
// the host compiler would ignore in a replayed file.
static void mark_cccc_spelled_attrs(VirtualMachine *vm, Token *tok) {
    if (!equal(tok, "[") || !equal(tok->next, "["))
        return;
    int depth = 0;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next) {
        if (equal(t, "["))
            depth++;
        else if (equal(t, "]") && --depth == 0)
            return;
        if (depth != 2 || !equal(t, "cccc") || !equal(t->next, ":") ||
            !equal(t->next->next, ":"))
            continue;
        Token         *name = t->next->next->next;
        const AttrDef *def  = lookup_attr(name->loc, name->len);
        if (def && def->cat != ATTR_CCCC) {
            cc_mark_cccc_only_file(vm, cc_token_used_in(t)->name);
            return;
        }
    }
}

static bool try_rewrite_cccc_keyword_attr(VirtualMachine *vm, Token **tok_ptr) {
    Token      *tok  = *tok_ptr;
    const char *name = cccc_keyword_alias_name(tok);
    if (!name)
        return false;

    Token *after     = tok->next;
    char  *args_text = "";
    if (after && equal(after, "(")) {
        int    depth = 0;
        char  *buf   = arena_format(vm, "(");
        Token *p     = after->next;
        while (p && p->kind != TK_EOF) {
            if (equal(p, "(")) {
                depth++;
                buf = arena_format(vm, "%s(", buf);
                p   = p->next;
                continue;
            }
            if (equal(p, ")")) {
                if (depth == 0) {
                    after = p->next;
                    break;
                }
                depth--;
                buf = arena_format(vm, "%s)", buf);
                p   = p->next;
                continue;
            }
            buf = arena_format(vm, "%s%.*s", buf, (int)p->len, p->loc);
            p   = p->next;
            if (p && !equal(p, ")") && !equal(p, "("))
                buf = arena_format(vm, "%s ", buf);
        }
        if (!p || p->kind == TK_EOF)
            error_tok(vm, tok, "unterminated '%s(' attribute", name);
        args_text = arena_format(vm, "%s)", buf);
    }

    char  *src = arena_format(vm, "[[cccc::%s%s]]\n", name, args_text);
    Token *new_toks     = shorthand_tokens(vm, tok, src, after);
    new_toks->at_bol    = tok->at_bol;
    new_toks->has_space = tok->has_space;

    *tok_ptr   = new_toks;
    return true;
}

// Parsed arguments from [[cccc::test(...)]] / __attribute__((test(...)))
typedef struct {
    const char *suite_name;
    const char *error_pat;
    bool        error_pat_negate;
    const char *test_name;
    long        timeout_ms;
    int         error_count;
    CmpOp       error_count_op;
    RetKind     ret_kind;
    CmpOp       ret_op;
    const char *ret_str_val;
    double      ret_epsilon_val;
    int         exit_code_val; // -1 = not set
    bool
        expect_compile_error; // true = any compile error passes the test
    const char *flags; // flags = "..." per-test CLI-flag string; NULL if unset
    // Per-test output assertions
    const char *expect_stderr;
    const char *reject_stderr;
    const char *expect_stdout;
    const char *reject_stdout;
    // RET_STRUCT: compound-literal field list and raw source span text
    TestRetField
         *ret_fields; // heap-alloc'd; ownership transferred to TestFnRecord
    char  *ret_struct_text; // heap-alloc'd strndup of the literal source span
    Token *ret_expr;        // RET_PENDING: expanded operand tokens
    Token *ret_lit_tok;     // RET_STRUCT: first token of the literal
    Token *ret_type_tok;    // RET_STRUCT: `struct`/`union` or typedef name
} TestArgs;

// Parsed arguments from [[cccc::test_setup(...)]] /
// __attribute__((test_setup(...)))
typedef struct {
    const char *name_pat;
    const char *suite;
    bool        once;
    bool        inherit;
} TestSetupArgs;

// First token at bracket depth 0 that is "," or `closer` (or TK_EOF).
static Token *scan_ret_operand(Token *p, const char *closer) {
    int depth = 0;
    for (; p->kind != TK_EOF; p = p->next) {
        if (equal(p, "(") || equal(p, "[") || equal(p, "{"))
            depth++;
        else if (depth == 0 && (equal(p, ",") || equal(p, closer)))
            break;
        else if (depth > 0 && (equal(p, ")") || equal(p, "]") || equal(p, "}")))
            depth--;
    }
    return p;
}

// Copy of [first, end) as an EOF-terminated list.
static Token *copy_token_range(VirtualMachine *vm, Token *first, Token *end) {
    Token  head = {};
    Token *cur  = &head;
    for (Token *t = first; t != end; t = t->next)
        cur = cur->next = copy_token(vm, t);
    cur->next = new_eof(vm, end);
    return head.next;
}

// Macro-expand [first, end) and run the post-preprocess passes the main stream
// gets, so the parser can read the result as an expression.
static Token *expand_ret_operand(VirtualMachine *vm, Token *first, Token *end) {
    Token *list = preprocess2(vm, copy_token_range(vm, first, end));
    cc_finish_pp_tokens(vm, list);
    for (Token *t = list; t; t = t->next)
        cc_finalize_line(t);
    return list;
}

// Source text of [first, end), or NULL when it does not lie in one buffer.
static char *ret_operand_text(Token *first, Token *end) {
    Token *last = first;
    while (last->next != end && last->next->kind != TK_EOF)
        last = last->next;
    if (last->file != first->file || last->loc < first->loc)
        return NULL;
    return strndup(first->loc, (last->loc + last->len) - first->loc);
}

// Free a TestRetField linked list (heap-allocated by parse_test_args),
// including nested RET_STRUCT children. Declared in compiler_types.h -- also called
// from TestFnRecord teardown (src/core/vm.c) so there is exactly one
// implementation.
void cc_free_ret_fields(TestRetField *f) {
    while (f) {
        TestRetField *next = f->next;
        free(f->name);
        if (f->kind == RET_STR)
            free(f->val.s);
        else if (f->kind == RET_STRUCT)
            cc_free_ret_fields(f->val.sub);
        free(f);
        f = next;
    }
}

bool ret_fields_pending(const TestRetField *f) {
    for (; f; f = f->next)
        if (f->kind == RET_PENDING ||
            (f->kind == RET_STRUCT && ret_fields_pending(f->val.sub)))
            return true;
    return false;
}

static bool is_ret_restrict(Token *t) {
    return equal(t, "restrict") || equal(t, "__restrict") ||
           equal(t, "__restrict__");
}

static bool is_ret_storage_class(Token *t) {
    return equal(t, "static") || equal(t, "constexpr") ||
           equal(t, "register") || equal(t, "thread_local") ||
           equal(t, "_Thread_local");
}

// Skips `const`, `volatile`, `_Atomic`, the C23 compound-literal storage-class
// specifiers and `restrict`; *restrict_tok records the first `restrict`. Stops
// at an `_Atomic(` specifier.
static Token *skip_ret_qualifiers(Token *t, Token **restrict_tok) {
    while (t) {
        if (is_ret_restrict(t)) {
            if (!*restrict_tok)
                *restrict_tok = t;
        } else if (!equal(t, "const") && !equal(t, "volatile") &&
                   !is_ret_storage_class(t) &&
                   !(equal(t, "_Atomic") &&
                     !(t->next && equal(t->next, "(")))) {
            break;
        }
        t = t->next;
    }
    return t;
}

// Matches `( struct|union TAG ) {` or `( TYPEDEF ) {` at p, with optional
// `const`/`volatile`/`_Atomic` and C23 storage-class specifiers before or
// after the type. Returns the token after the '{' (NULL when p is not a typed
// compound literal); *type_tok is the `struct`/`union` keyword or the typedef
// name. A `restrict` qualifier or an `_Atomic(TYPE)` specifier is a compile
// error.
static Token *ret_literal_body(VirtualMachine *vm, Token *p, Token **type_tok) {
    if (!equal(p, "(") || !p->next)
        return NULL;
    Token *restrict_tok = NULL;
    Token *t            = skip_ret_qualifiers(p->next, &restrict_tok);
    if (!t)
        return NULL;
    if (equal(t, "_Atomic") && t->next && equal(t->next, "(")) {
        Token *u = t->next->next;
        while (u && u->kind != TK_EOF && !equal(u, ")") && !equal(u, "{"))
            u = u->next;
        if (u && equal(u, ")") && u->next && equal(u->next, ")") &&
            u->next->next && equal(u->next->next, "{"))
            error_tok(vm, t,
                      "the '_Atomic(...)' specifier is not supported in a "
                      "return= literal type; write '_Atomic TYPE'");
        return NULL;
    }
    Token *type = t;
    if (equal(t, "struct") || equal(t, "union")) {
        if (!t->next || t->next->kind != TK_IDENT)
            return NULL;
        t = t->next;
    } else if (t->kind != TK_IDENT) {
        return NULL;
    }
    Token *end = skip_ret_qualifiers(t->next, &restrict_tok);
    if (!end || !equal(end, ")") || !end->next || !equal(end->next, "{"))
        return NULL;
    if (restrict_tok) {
        char name[160];
        if (type != t)
            snprintf(name, sizeof(name), "%.*s %.*s", type->len, type->loc,
                     t->len, t->loc);
        else
            snprintf(name, sizeof(name), "%.*s", t->len, t->loc);
        error_tok(vm, restrict_tok,
                  "'%.*s' cannot qualify the return= literal type '%s'",
                  restrict_tok->len, restrict_tok->loc, name);
    }
    *type_tok = type;
    return end->next->next;
}

// Max nesting depth accepted for a compound-literal return= assertion
// (struct-in-struct, array-of-struct, etc). Guards against runaway
// recursion on a malformed/adversarial attribute; deeper literals are a
// compile error.
#define CCCC_RET_FIELD_MAX_DEPTH 8

// Recursively parse a brace-delimited initializer list for a return=
// compound-literal assertion: `{ [.name =] value, ... }`. *p_ptr must point
// to the first token *after* the opening '{'; it is left just past the
// matching '}' and the parsed field list is returned (caller owns, free with
// cc_free_ret_fields). A `value` may itself be a nested initializer --
// `(struct|union TAG){...}`, `(TYPEDEF){...}` or a bare `{...}` -- which
// recurses with depth+1,
// producing a RET_STRUCT field whose `val.sub` is the child list. Entries
// without a `.name =` designator are positional (used for array-element
// lists) and get `name == NULL`. If out_close is non-NULL, *out_close receives
// the matching '}' token.
//
// Malformed syntax or excess depth is a compile error.
static TestRetField *parse_ret_init_list(VirtualMachine *vm, Token **p_ptr,
                                         Token **out_close, int depth) {
    Token *p = *p_ptr;
    if (depth > CCCC_RET_FIELD_MAX_DEPTH)
        error_tok(vm, p,
                  "compound-literal return= assertion nested too deeply "
                  "(max %d levels)",
                  CCCC_RET_FIELD_MAX_DEPTH);

    TestRetField *fields = NULL, **ftail = &fields;

    while (p->kind != TK_EOF && !equal(p, "}")) {
        char  *fname     = NULL;
        Token *fname_tok = NULL;
        CmpOp  fop       = CMP_NONE;
        if (equal(p, ".")) {
            p = p->next;
            if (p->kind != TK_IDENT)
                error_tok(vm, p, "expected a field name after '.' in return=");
            fname     = strndup(p->loc, p->len);
            fname_tok = p;
            p         = p->next;
            if (!equal(p, "=") && !equal(p, "!="))
                error_tok(vm, p,
                          "expected '=' or '!=' after the field name '%s'",
                          fname);
            fop = equal(p, "!=") ? CMP_NE : CMP_EQ;
            p   = p->next;
        }
        // else: no designator -- positional entry (array-element list)

        Token        *nested_type     = NULL;
        Token        *nested_body     = ret_literal_body(vm, p, &nested_type);
        bool          is_nested_typed = nested_body != NULL;
        bool          is_nested_bare = equal(p, "{");

        RetKind       fkind          = RET_NONE;
        const char   *sval           = NULL;
        Token        *fexpr          = NULL;
        TestRetField *sub            = NULL;

        if (is_nested_typed || is_nested_bare) {
            if (fop == CMP_NE)
                error_tok(vm, p,
                          "'!=' does not apply to a nested compound literal");
            p     = is_nested_typed ? nested_body : p->next;
            sub   = parse_ret_init_list(vm, &p, NULL, depth + 1);
            fkind = RET_STRUCT;
        } else {
            Token *vend = scan_ret_operand(p, "}");
            if (vend == p)
                error_tok(vm, p, "missing value in return= compound literal");
            if (p->kind == TK_STR && p->next == vend) {
                fkind = RET_STR;
                sval  = tok_lit(p)->str;
            } else {
                fkind = RET_PENDING;
                fexpr = copy_token_range(vm, p, vend);
            }
            p = vend;
        }

        TestRetField *f = calloc(1, sizeof(TestRetField));
        f->name         = fname;
        f->name_tok     = fname_tok;
        f->kind         = fkind;
        f->op           = fop;
        if (fkind == RET_STR)
            f->val.s = sval ? strdup(sval) : NULL;
        else if (fkind == RET_STRUCT) {
            f->val.sub  = sub;
            f->type_tok = nested_type;
        }
        else
            f->val.expr = fexpr;
        *ftail = f;
        ftail  = &f->next;

        if (equal(p, ","))
            p = p->next;
    }

    if (!equal(p, "}"))
        error_tok(vm, p, "unterminated compound literal in return=");
    if (out_close)
        *out_close = p;
    *p_ptr = p->next;
    return fields;
}

// A test or hook attribute's argument list, read option by option.
typedef struct {
    Token      *tok;  // the next token
    Token      *name; // the current option
    const char *seen[16];
    int         seen_len;
} TestOptions;

// Whether the next option is `name`; moves past the name.
static bool test_option(VirtualMachine *vm, TestOptions *o, const char *name) {
    if (!equal(o->tok, name))
        return false;
    for (int i = 0; i < o->seen_len; i++)
        if (!strcmp(o->seen[i], name))
            error_tok(vm, o->tok, "'%s' is given twice", name);
    o->seen[o->seen_len++] = name;
    o->name                = o->tok;
    o->tok                 = o->tok->next;
    return true;
}

// Moves to the next option, past the comma; false at the end of the list.
static bool next_test_option(VirtualMachine *vm, TestOptions *o) {
    if (equal(o->tok, ")"))
        return false;
    if (o->name) {
        o->tok = skip(vm, o->tok, ",");
        if (equal(o->tok, ")"))
            return false;
    }
    return true;
}

static CmpOp test_option_op(VirtualMachine *vm, TestOptions *o) {
    static const struct {
        const char *text;
        CmpOp       op;
    } ops[] = {{"=", CMP_EQ},  {"==", CMP_EQ}, {"!=", CMP_NE}, {"<=", CMP_LE},
               {"<", CMP_LT},  {">=", CMP_GE}, {">", CMP_GT}};
    for (size_t i = 0; i < sizeof(ops) / sizeof(*ops); i++)
        if (equal(o->tok, ops[i].text)) {
            o->tok = o->tok->next;
            return ops[i].op;
        }
    error_tok(vm, o->tok, "'%.*s' needs a value", o->name->len, o->name->loc);
}

// The macro-expanded value of the current option.
static Token *test_option_value(VirtualMachine *vm, TestOptions *o) {
    Token *start = o->tok;
    o->tok       = scan_ret_operand(start, ")");
    if (o->tok == start)
        error_tok(vm, o->name, "'%.*s' needs a value", o->name->len,
                  o->name->loc);
    return expand_ret_operand(vm, start, o->tok);
}

static const char *test_option_string(VirtualMachine *vm, TestOptions *o) {
    Token *start = o->tok;
    Token *val   = test_option_value(vm, o);
    if (val->kind != TK_STR || tok_lit(val)->ty->base->size != 1)
        error_tok(vm, start, "'%.*s' takes a string", o->name->len,
                  o->name->loc);
    if (val->next->kind != TK_EOF)
        error_tok(vm, val->next, "expected ','");
    return tok_lit(val)->str;
}

static const char *test_option_eq_string(VirtualMachine *vm, TestOptions *o) {
    o->tok = skip(vm, o->tok, "=");
    return test_option_string(vm, o);
}

// A number, which cannot be negative.
static Token *test_option_number(VirtualMachine *vm, TestOptions *o,
                                 bool allow_float) {
    Token *start = o->tok;
    Token *val   = test_option_value(vm, o);
    if (val->kind != TK_NUM ||
        (!allow_float && is_flonum(tok_lit(val)->ty)))
        error_tok(vm, start, "'%.*s' takes a%s number", o->name->len,
                  o->name->loc, allow_float ? "" : " whole");
    if (val->next->kind != TK_EOF)
        error_tok(vm, val->next, "expected ','");
    return val;
}

static long test_option_int(VirtualMachine *vm, TestOptions *o, long max) {
    Token   *start = o->tok;
    long long val  = tok_lit(test_option_number(vm, o, false))->val;
    if (val < 0 || val > max)
        error_tok(vm, start, "'%.*s' is at most %ld", o->name->len,
                  o->name->loc, max);
    return (long)val;
}

static void unknown_test_option(VirtualMachine *vm, Token *tok,
                                const char *attr) {
    error_tok(vm, tok, "%s has no option '%.*s'", attr, tok->len, tok->loc);
}

// Parse test(...) argument list. *p_ptr must point to the first token inside
// the opening "("; on return it points to the closing ")".
static void parse_test_args(VirtualMachine *vm, Token **p_ptr, TestArgs *out) {
    TestOptions o = {.tok = *p_ptr};
    while (next_test_option(vm, &o)) {
        if (test_option(vm, &o, "suite")) {
            out->suite_name = test_option_eq_string(vm, &o);
        } else if (test_option(vm, &o, "name")) {
            out->test_name = test_option_eq_string(vm, &o);
        } else if (test_option(vm, &o, "error")) {
            Token *op_tok = o.tok;
            CmpOp  op     = test_option_op(vm, &o);
            if (op != CMP_EQ && op != CMP_NE)
                error_tok(vm, op_tok, "'error' supports only '=' and '!='");
            out->error_pat        = test_option_string(vm, &o);
            out->error_pat_negate = op == CMP_NE;
        } else if (test_option(vm, &o, "expect_compile_error")) {
            out->expect_compile_error = true;
            if (equal(o.tok, "=")) {
                o.tok = o.tok->next;
                if (!equal(o.tok, "true") && !equal(o.tok, "false"))
                    error_tok(vm, o.tok,
                              "'expect_compile_error' takes true or false");
                out->expect_compile_error = equal(o.tok, "true");
                o.tok                     = o.tok->next;
            }
        } else if (test_option(vm, &o, "timeout")) {
            o.tok           = skip(vm, o.tok, "=");
            out->timeout_ms = test_option_int(vm, &o, LONG_MAX);
        } else if (test_option(vm, &o, "error_count")) {
            out->error_count_op = test_option_op(vm, &o);
            out->error_count    = (int)test_option_int(vm, &o, INT_MAX);
        } else if (test_option(vm, &o, "return")) {
            CmpOp  op = test_option_op(vm, &o);
            Token *p  = o.tok;
            Token *opnd_end = scan_ret_operand(p, ")");
            if (opnd_end == p)
                error_tok(vm, o.name, "return= needs a value");
            char  *opnd_text = ret_operand_text(p, opnd_end);
            Token *x         = expand_ret_operand(vm, p, opnd_end);
            o.tok            = opnd_end;

            // Compound literal: (struct|union TAG){...} or (TYPEDEF){...}
            Token *lit_type = NULL;
            Token *lit_body = ret_literal_body(vm, x, &lit_type);
            if (lit_body) {
                if (op != CMP_EQ && op != CMP_NE)
                    error_tok(vm, x,
                              "a struct return= assertion supports only '=' "
                              "and '!='");
                Token *q           = lit_body;
                out->ret_fields    = parse_ret_init_list(vm, &q, NULL, 1);
                out->ret_lit_tok   = x;
                out->ret_type_tok  = lit_type;
                if (q->kind != TK_EOF)
                    error_tok(vm, q,
                              "unexpected tokens after the compound literal "
                              "in return=");
                out->ret_struct_text = opnd_text;
                out->ret_kind        = RET_STRUCT;
                out->ret_op          = op;
            } else if (x->kind == TK_STR && x->next->kind == TK_EOF) {
                out->ret_kind    = RET_STR;
                out->ret_op      = op;
                out->ret_str_val = tok_lit(x)->str;
                free(opnd_text);
            } else {
                // Names, casts, sizeof and arithmetic fold at parse time
                // (resolve_test_returns).
                out->ret_kind = RET_PENDING;
                out->ret_op   = op;
                out->ret_expr = x;
                free(opnd_text);
            }
        } else if (test_option(vm, &o, "exit_code")) {
            o.tok              = skip(vm, o.tok, "=");
            out->exit_code_val = (int)test_option_int(vm, &o, 255);
        } else if (test_option(vm, &o, "return_epsilon")) {
            o.tok       = skip(vm, o.tok, "=");
            Token *val  = test_option_number(vm, &o, true);
            out->ret_epsilon_val = is_flonum(tok_lit(val)->ty)
                                       ? (double)tok_lit(val)->fval
                                       : (double)tok_lit(val)->val;
        } else if (test_option(vm, &o, "flags")) {
            out->flags = test_option_eq_string(vm, &o);
        } else if (test_option(vm, &o, "expect_stderr")) {
            out->expect_stderr = test_option_eq_string(vm, &o);
        } else if (test_option(vm, &o, "reject_stderr")) {
            out->reject_stderr = test_option_eq_string(vm, &o);
        } else if (test_option(vm, &o, "expect_stdout")) {
            out->expect_stdout = test_option_eq_string(vm, &o);
        } else if (test_option(vm, &o, "reject_stdout")) {
            out->reject_stdout = test_option_eq_string(vm, &o);
        } else {
            unknown_test_option(vm, o.tok, "test");
        }
    }
    *p_ptr = o.tok;
}

// Parse test_setup/teardown(...) argument list. *p_ptr must point to the first
// token inside the opening "("; on return it points to the closing ")".
static void parse_test_setup_args(VirtualMachine *vm, Token **p_ptr,
                                  TestSetupArgs *out, const char *attr) {
    TestOptions o = {.tok = *p_ptr};
    while (next_test_option(vm, &o)) {
        if (test_option(vm, &o, "name"))
            out->name_pat = test_option_eq_string(vm, &o);
        else if (test_option(vm, &o, "suite"))
            out->suite = test_option_eq_string(vm, &o);
        else if (test_option(vm, &o, "once"))
            out->once = true;
        else if (test_option(vm, &o, "inherit"))
            out->inherit = true;
        else
            unknown_test_option(vm, o.tok, attr);
    }
    *p_ptr = o.tok;
}

// Scan the attribute argument list of a GNU __attribute__(( ... )) or C23
// [[ ... ]] block for [[cccc::comptime]], __attribute__((comptime)), and the
// inline modifier. The old [[cccc::macro]] / __attribute__((macro)) spellings
// are rejected with a deprecation error directing the user to
// [[cccc::comptime]]. If a comptime marker is found, extract the following
// function or variable definition from the token stream, register it as a
// MacroFn or ComptimeVar, update *tok_ptr to the token after the extracted
// definition, and return true.
//
// If the attribute block contains no macro/comptime marker (e.g. [[nodiscard]],
// __attribute__((unused))), *tok_ptr is left unchanged and the function returns
// false so the token flows to the parser as normal.
// a declaration inside comptime-executed code (whether marked with
// [[cccc::comptime]] or written inside a `#pragma cccc comptime begin/end`
// region) that starts with `typedef` is a type declaration, never a comptime
// function or a comptime variable -- it declares no object, so neither the
// function/variable dispatch heuristics below nor
// pointer/string-variable check apply to it. Keywords are still TK_IDENT at
// this point in preprocessing (convert_pp_tokens hasn't run yet), so this is
// a plain identifier-text comparison.
static bool starts_with_typedef(Token *tok) {
    return tok && tok->kind == TK_IDENT && equal(tok, "typedef");
}

// The attribute `name` of the group from `tok` to `end`, written `cccc::name`
// or as a name of `__attribute__`; NULL when it has none.
static Token *find_cccc_attr(Token *tok, Token *end, const char *name) {
    bool gnu = equal(tok, "__attribute__");
    for (int depth = 0; tok != end && tok->kind != TK_EOF; tok = tok->next) {
        if (equal(tok, "("))
            depth++;
        else if (equal(tok, ")"))
            depth--;
        if (gnu && depth == 2 && (equal(tok, "(") || equal(tok, ",")) &&
            equal(tok->next, name))
            return tok->next;
        if (equal(tok, "cccc") && equal(tok->next, ":") &&
            equal(tok->next->next, ":") &&
            equal(tok->next->next->next, name))
            return tok->next->next->next;
    }
    return NULL;
}

// The first `name` attribute in the consecutive groups from `tok`.
static Token *find_in_attr_groups(Token *tok, const char *name) {
    for (Token *end; (end = skip_attr_group(tok)) != tok; tok = end) {
        Token *found = find_cccc_attr(tok, end, name);
        if (found)
            return found;
    }
    return NULL;
}

#define OPERATOR_ON_COMPTIME                                                   \
    "a comptime function takes [[cccc::comptime(operator(...))]]"

// The parentheses of one comptime(operator(...)).
typedef struct ComptimeOperator {
    struct ComptimeOperator *next;
    Token                   *open, *close;
} ComptimeOperator;

// The marker tokens binding `ops` to `name`, in front of `rest`.
static Token *operator_bind_tokens(VirtualMachine *vm, ComptimeOperator *ops,
                                   Token *name, Token *rest) {
    Token  head = {};
    Token *cur  = &head;
    for (; ops; ops = ops->next) {
        Token *kw     = cur->next = copy_token(vm, ops->open);
        kw->kind      = TK_IDENT;
        kw->loc       = (char *)cc_operator_bind_text;
        kw->len       = (int)strlen(cc_operator_bind_text);
        kw->at_bol    = true;
        kw->has_space = false;
        cur           = kw;
        for (Token *t = ops->open; t != ops->close->next; t = t->next) {
            cur         = cur->next = copy_token(vm, t);
            cur->at_bol = false;
        }
        cur            = cur->next = copy_token(vm, name);
        cur->at_bol    = false;
        cur->has_space = true;
        cur            = cur->next = copy_token(vm, ops->close);
        cur->loc       = ";";
        cur->len       = 1;
        cur->at_bol    = false;
    }
    cur->next = rest;
    return head.next;
}

// Reads a string argument of a comptime option, `p` being the "(" or "," before
// it, and returns the token after the string.
static Token *read_option_string(VirtualMachine *vm, Token *p,
                                 const char *option, const char *what,
                                 char **out) {
    p = p->next;
    if (p->kind != TK_STR)
        error_tok(vm, p, "comptime(%s(...)) expects a string literal %s",
                  option, what);
    // Adjacent literals are not joined yet during preprocessing. Lengths come
    // from the literal's type: the text may hold a NUL.
    size_t len  = 0;
    Token *last = p;
    for (Token *t = p; t->kind == TK_STR; t = t->next) {
        if (tok_lit(t)->ty->base->size != 1)
            error_tok(vm, t,
                      "comptime(%s(...)) %s must be a plain (narrow) string "
                      "literal",
                      option, what);
        len  += (size_t)tok_lit(t)->ty->array_len - 1;
        last  = t;
    }
    char  *text = arena_alloc(&vm->compiler.parser_arena, len + 1);
    size_t off  = 0;
    for (Token *t = p;; t = t->next) {
        size_t piece = (size_t)tok_lit(t)->ty->array_len - 1;
        memcpy(text + off, tok_lit(t)->str, piece);
        off += piece;
        if (t == last)
            break;
    }
    text[off] = '\0';
    *out      = text;
    return last->next;
}

static bool is_identifier_string(const char *s) {
    if (!isalpha((unsigned char)*s) && *s != '_')
        return false;
    while (isalnum((unsigned char)*s) || *s == '_')
        s++;
    return !*s;
}

// attribute("name") or attribute("ns", "name"). The result is the key a use is
// matched against: the name alone in `cccc`, else "ns::name".
static Token *read_attribute_option(VirtualMachine *vm, Token *p, char **key) {
    Token *spec = p->next->next;
    char  *ns = "cccc", *name = NULL;
    skip(vm, p->next, "(");
    Token *end = read_option_string(vm, p->next, "attribute",
                                    "attribute name", &name);
    if (equal(end, ",")) {
        ns = name;
        end = read_option_string(vm, end, "attribute", "attribute name", &name);
    }
    end = skip(vm, end, ")");

    if (!*ns || !strcmp(ns, "gnu") || !strcmp(ns, "__gnu__") ||
        !strcmp(ns, "clang") || !strcmp(ns, "__clang__"))
        error_tok(vm, spec, "attribute handlers cannot use the '%s' namespace",
                  ns);
    if (!is_identifier_string(ns) || !is_identifier_string(name))
        error_tok(vm, spec, "attribute(...) expects identifiers");
    bool cccc = !strcmp(ns, "cccc");
    const AttrDef *def = lookup_attr(name, strlen(name));
    if (cccc && def && attr_is_ccccs_own(def))
        error_tok(vm, spec, "'cccc::%s' is a built-in attribute", name);
    if (cccc && def && def->cat == ATTR_STD)
        error_tok(vm, spec, "'@%s' means [[%s]], which a handler cannot take",
                  name, name);
    if (cccc) {
        *key = name;
    } else {
        size_t len = strlen(ns) + strlen(name) + 3;
        *key       = arena_alloc(&vm->compiler.parser_arena, len);
        snprintf(*key, len, "%s::%s", ns, name);
    }
    return end;
}

static bool is_builtin_cccc_pragma(const char *name);

// words("a", "b"...): bare words the handler's attributes take as a sole
// argument, kept as keys "word <w>" that no attribute can spell.
static Token *read_words_option(VirtualMachine *vm, Token *p,
                                StringArray *attribute_names) {
    Token *end = p->next;
    skip(vm, end, "(");
    do {
        char *word = NULL;
        end = read_option_string(vm, end, "words", "word", &word);
        if (!is_identifier_string(word))
            error_tok(vm, p, "words(...) expects identifiers");
        arena_strarray_push(vm, attribute_names,
                            arena_format(vm, "word %s", word));
    } while (equal(end, ","));
    return skip(vm, end, ")");
}

// `tokens` and `before_body`, kept as keys "opt <option>".
static bool is_handler_flag(Token *p) {
    return equal(p, "tokens") || equal(p, "before_body");
}

// region("name"[, "on-attribute"[, "off-attribute"]]), as the key of an
// attribute handler (see region.c).
static Token *read_region_option(VirtualMachine *vm, Token *p,
                                 StringArray *attribute_names) {
    char *part[3] = {"", "", ""};
    Token *spec   = p;
    skip(vm, p->next, "(");
    Token *end = read_option_string(vm, p->next, "region", "region name",
                                    &part[0]);
    for (int i = 1; i < 3 && equal(end, ","); i++)
        end = read_option_string(vm, end, "region", "attribute name", &part[i]);
    end = skip(vm, end, ")");
    if (!*part[0] || strchr(part[0], ' ') || strchr(part[1], ' ') ||
        strchr(part[2], ' '))
        error_tok(vm, spec, "region(...) expects names without spaces");
    arena_strarray_push(vm, attribute_names,
                        arena_format(vm, "region %s %s %s", part[0], part[1],
                                     part[2]));
    return end;
}

// pragma("name") or pragma("ns", "name"), pushed onto *end.
static Token *read_pragma_option(VirtualMachine *vm, Token *p,
                                 SyntaxReg **list) {
    Token *spec = p->next->next;
    char  *ns = "cccc", *name = NULL;
    skip(vm, p->next, "(");
    Token *end =
        read_option_string(vm, p->next, "pragma", "pragma name", &name);
    if (equal(end, ",")) {
        ns  = name;
        end = read_option_string(vm, end, "pragma", "pragma name", &name);
    }
    end = skip(vm, end, ")");

    static const char *const reserved[] = {
        "GCC", "clang", "STDC", "omp", "once", "pack", "macro", "comptime"};
    bool taken = !*ns;
    for (size_t i = 0; i < sizeof(reserved) / sizeof(*reserved); i++)
        taken |= !strcmp(ns, reserved[i]);
    if (taken)
        error_tok(vm, spec, "pragma handlers cannot use the '%s' namespace",
                  ns);
    if (!is_identifier_string(ns) || !is_identifier_string(name))
        error_tok(vm, spec, "pragma(...) expects identifiers");
    if (!strcmp(ns, "cccc") && (is_builtin_cccc_pragma(name) ||
                                !strcmp(name, "once") ||
                                !strcmp(name, "pack")))
        error_tok(vm, spec, "'#pragma %s' is built in", name);

    SyntaxReg *reg = arena_alloc(&vm->compiler.parser_arena, sizeof(*reg));
    *reg           = (SyntaxReg){
        .name    = arena_format(vm, "%s %s", ns, name),
        .ns      = ns,
        .pragma  = name,
        .def_tok = spec,
    };
    while (*list)
        list = &(*list)->next;
    *list = reg;
    return end;
}

static void check_syntax_name(VirtualMachine *vm, Token *tok,
                              const char *spec) {
    int len = 0;
    while (isalnum((unsigned char)spec[len]) || spec[len] == '_')
        len++;
    if (len == 0 || isdigit((unsigned char)spec[0]))
        error_tok(vm, tok, "syntax(...) must start with a name");
    // `$` continues an identifier, so `name$x` is not a name and a capture.
    if (spec[len] == '$')
        error_tok(vm, tok, "syntax(...) needs a space before '$'");
    if (is_keyword_name(spec, len))
        error_tok(vm, tok, "'%.*s' is a keyword and cannot be a syntax macro",
                  len, spec);
}

static void check_reader_name(VirtualMachine *vm, Token *tok,
                              const char *name) {
    int len = 0;
    while (isalnum((unsigned char)name[len]) || name[len] == '_')
        len++;
    if (len == 0 || name[len] || isdigit((unsigned char)name[0]))
        error_tok(vm, tok, "reader(...) expects one name");
    if (is_keyword_name(name, len))
        error_tok(vm, tok, "'%s' is a keyword and cannot be a reader", name);
}

// `syntax_name` holds the spec of syntax("...") or, with `is_reader`, the name
// of reader("...").
static void read_macro_attr_options(VirtualMachine *vm, Token *macro_tok,
                                    StringArray *attribute_names,
                                    char **syntax_name,
                                    bool *is_reader,
                                    ComptimeOperator **operators,
                                    SyntaxReg        **pragmas) {
    if (!macro_tok || !macro_tok->next || !equal(macro_tok->next, "("))
        return;

    Token *p = macro_tok->next->next;
    while (p && p->kind != TK_EOF && !equal(p, ")")) {
        if (equal(p, ",")) {
            p = p->next;
            continue;
        }
        if (equal(p, "inline")) {
            error_tok(vm, p,
                      "[[cccc::comptime(inline)]] is no longer supported; "
                      "use [[cccc::comptime]] — all comptime functions are "
                      "callable in expression position");
            p = p->next;
            continue;
        }
        if (equal(p, "operator")) {
            ComptimeOperator *op =
                arena_alloc(&vm->compiler.parser_arena, sizeof *op);
            *op = (ComptimeOperator){.open = p->next};
            skip(vm, op->open, "(");
            int depth = 0;
            for (p = op->open; p->kind != TK_EOF; p = p->next) {
                if (equal(p, "("))
                    depth++;
                else if (equal(p, ")") && --depth == 0)
                    break;
            }
            if (p->kind == TK_EOF)
                error_tok(vm, op->open, "unterminated operator(...)");
            op->close = p;
            p         = p->next;
            while (*operators)
                operators = &(*operators)->next;
            *operators = op;
        } else if (equal(p, "attribute")) {
            char *key = NULL;
            p         = read_attribute_option(vm, p, &key);
            bool have = false;
            for (int i = 0; i < attribute_names->len; i++)
                have |= !strcmp(attribute_names->data[i], key);
            if (!have)
                arena_strarray_push(vm, attribute_names, key);
        } else if (equal(p, "words")) {
            p = read_words_option(vm, p, attribute_names);
        } else if (is_handler_flag(p)) {
            arena_strarray_push(vm, attribute_names,
                                arena_format(vm, "opt %.*s", p->len, p->loc));
            p = p->next;
        } else if (equal(p, "struct_functions")) {
            arena_strarray_push(vm, attribute_names, "struct functions");
            p = p->next;
        } else if (equal(p, "region")) {
            p = read_region_option(vm, p, attribute_names);
        } else if (equal(p, "pragma")) {
            p = read_pragma_option(vm, p, pragmas);
        } else if (equal(p, "syntax") || equal(p, "reader")) {
            bool   reader = equal(p, "reader");
            Token *spec   = p->next->next;
            if (*syntax_name && reader != *is_reader)
                error_tok(vm, macro_tok,
                          "a comptime function cannot be both a syntax macro "
                          "and a reader");
            *is_reader = reader;
            skip(vm, p->next, "(");
            p = read_option_string(vm, p->next, reader ? "reader" : "syntax",
                                   reader ? "name" : "pattern", syntax_name);
            p = skip(vm, p, ")");
            if (reader)
                check_reader_name(vm, spec, *syntax_name);
            else
                check_syntax_name(vm, spec, *syntax_name);
        } else {
            error_tok(vm, p, "unknown comptime attribute option '%.*s'",
                      p->len, p->loc);
        }
        if (*operators && (attribute_names->len || *syntax_name))
            error_tok(vm, macro_tok,
                      "a comptime function cannot be both an operator and "
                      "another kind of handler");
        if (*pragmas &&
            (*operators || attribute_names->len || *syntax_name))
            error_tok(vm, macro_tok,
                      "a comptime function cannot be both a pragma handler "
                      "and another kind of handler");
        if (attribute_names->len && *syntax_name)
            error_tok(vm, macro_tok,
                      "a comptime function cannot be both an attribute handler "
                      "and a %s",
                      *is_reader ? "reader" : "syntax macro");
    }
    const char *extra   = NULL;
    bool        handles = false;
    for (int i = 0; i < attribute_names->len; i++) {
        const char *key = attribute_names->data[i];
        if (!strncmp(key, "word ", 5))
            extra = "words(...)";
        else if (!strncmp(key, "opt ", 4))
            extra = key + 4;
        else
            handles = true;
    }
    if (extra && !handles)
        error_tok(vm, macro_tok, "%s needs an attribute(...)", extra);
    for (int i = 0; attribute_names->len > 1 && i < attribute_names->len; i++)
        if (!strcmp(attribute_names->data[i], "struct functions"))
            error_tok(vm, macro_tok,
                      "a struct_functions handler takes no other option");
}

// Records a syntax macro case or a reader at the point the preprocessor has
// reached.
static void register_syntax_macro(VirtualMachine *vm, char *spec,
                                  Token *fn_tok, bool reader) {
    if (!vm->compiler.pp_records_syntax)
        return;
    int len = 0;
    while (isalnum((unsigned char)spec[len]) || spec[len] == '_')
        len++;
    char *rest = spec + len;
    while (isspace((unsigned char)*rest))
        rest++;
    SyntaxReg *reg = arena_alloc(&vm->compiler.parser_arena, sizeof(SyntaxReg));
    *reg           = (SyntaxReg){
                  .name    = arena_strndup(vm, spec, len),
                  .pattern = *rest ? rest : NULL,
                  .fn_name = arena_strndup(vm, fn_tok->loc, fn_tok->len),
                  .def_tok = fn_tok,
                  .after   = vm->compiler.pp_out_last,
                  .input   = vm->compiler.comptime.cur_input,
                  .reader  = reader,
    };
    // The passes after preprocessing join runs of literals into the first, so
    // anchor on a token that stays.
    if (reg->after &&
        (reg->after->kind == TK_STR || reg->after->kind == TK_RAW)) {
        reg->after = NULL;
        for (Token *t = vm->compiler.pp_out_first; t; t = t->next) {
            if (t->kind != TK_STR && t->kind != TK_RAW)
                reg->after = t;
            if (t == vm->compiler.pp_out_last)
                break;
        }
    }
    SyntaxReg **end = &vm->compiler.syntax_regs;
    while (*end)
        end = &(*end)->next;
    *end = reg;
}

// Parameters of the function whose parameter list opens at `p`.
static int count_params(Token *p) {
    if (equal(p->next, ")") ||
        (equal(p->next, "void") && equal(p->next->next, ")")))
        return 0;
    int count = 1, depth = 0;
    for (; p->kind != TK_EOF; p = p->next) {
        if (equal(p, "("))
            depth++;
        else if (equal(p, ")") && --depth == 0)
            break;
        else if (depth == 1 && equal(p, ","))
            count++;
    }
    return count;
}

// A pragma whose handlers only another file has: ignoring it would silently
// drop what it asks for.
static void error_elsewhere(VirtualMachine *vm, Token *tok, const char *ns) {
    error_tok(vm, tok,
              "namespace '%s' has handlers, but not in this file: #include "
              "the library that defines them",
              ns);
}

static void register_pragmas(VirtualMachine *vm, SyntaxReg *reg,
                             Token *fn_tok) {
    if (!vm->compiler.pp_records_syntax)
        return;
    int params = count_params(fn_tok->next);
    if (params != 1 && params != 2)
        error_tok(vm, fn_tok,
                  "a pragma handler must be declared "
                  "'Token *f(TokCursor *)' or "
                  "'Token *f(TokCursor *, Token *)'");
    for (SyntaxReg *next; reg; reg = next) {
        next         = reg->next;
        reg->next    = NULL;
        reg->fn_name = arena_strndup(vm, fn_tok->loc, fn_tok->len);
        reg->def_tok = fn_tok;
        reg->input   = vm->compiler.comptime.cur_input;
        reg->block   = params == 2;

        for (PragmaMiss *m = vm->compiler.pragma_misses; m; m = m->next) {
            if (!equal(m->tok, reg->ns))
                continue;
            if (m->input == reg->input)
                error_tok(vm, m->tok,
                          "this pragma comes before a handler of namespace "
                          "'%s' is defined",
                          reg->ns);
            // Between files only: a session may load a library later.
            if (m->input >= 0 && reg->input >= 0)
                error_elsewhere(vm, m->tok, reg->ns);
        }

        SyntaxReg **end = &vm->compiler.pragma_regs;
        for (; *end; end = &(*end)->next) {
            SyntaxReg *other = *end;
            if (other->input != reg->input || strcmp(other->name, reg->name))
                continue;
            // A header without a guard, included twice.
            if (!strcmp(other->fn_name, reg->fn_name))
                break;
            error_tok(vm, fn_tok,
                      "'#pragma %s' has two handlers, the first at %s:%d",
                      reg->name, cc_tok_file(other->def_tok),
                      cc_tok_line(other->def_tok));
        }
        if (!*end)
            *end = reg;
    }
}

// The argument of build("default"); `p` is the first token inside the
// parentheses.
static void read_build_options(VirtualMachine *vm, Token *p, bool *is_default) {
    if (p && p->kind == TK_STR && p->next && equal(p->next, ")")) {
        if (p->len != 9 || memcmp(p->loc, "\"default\"", 9))
            error_tok(vm, p, "build(%.*s): the only option is \"default\"",
                      p->len, p->loc);
        *is_default = true;
        return;
    }
    if (p && !equal(p, ")"))
        error_tok(vm, p, "build takes no argument but \"default\"");
}

bool try_extract_attr_macro(VirtualMachine *vm, Token **tok_ptr,
                            bool emit_scan) {
    Token *tok         = *tok_ptr;
    bool   is_gnu_attr = false;
    bool   is_c23_attr = false;

    if (equal(tok, "__attribute__") && tok->next && equal(tok->next, "(") &&
        tok->next->next && equal(tok->next->next, "("))
        is_gnu_attr = true;
    else if (equal(tok, "[") && tok->next && equal(tok->next, "["))
        is_c23_attr = true;

    if (!is_gnu_attr && !is_c23_attr)
        return false;

    // Scan inside the attribute argument list for macro/comptime/test/inline
    // markers.
    bool  is_comptime_kind     = false;
    bool  is_test_kind         = false;
    bool  is_setup_kind        = false;
    bool  is_teardown_kind     = false;
    bool  is_build_kind    = false;
    bool  build_is_default = false;
    StringArray attribute_names = {0};
    char      *syntax_name = NULL;
    SyntaxReg *pragmas     = NULL;
    bool     is_reader      = false;
    ComptimeOperator *operators = NULL;
    Token   *attr_end       = NULL;
    TestArgs ta             = {0};
    ta.error_count_op       = CMP_NONE;
    ta.ret_op               = CMP_EQ;
    ta.exit_code_val        = -1;
    TestSetupArgs tsa       = {0};

    Token *scan  = is_gnu_attr ? tok->next->next->next // skip __attribute__ ( (
                               : tok->next->next;      // skip [ [
    int    depth = 0;
    int    paren_depth = 0; // [[...]] only: arguments are not attribute names

    for (Token *t = scan; t && t->kind != TK_EOF; t = t->next) {
        if (is_gnu_attr) {
            if (equal(t, "(")) {
                depth++;
                continue;
            }
            if (equal(t, ")")) {
                if (depth == 0) {
                    if (t->next && equal(t->next, ")"))
                        attr_end = t->next->next;
                    break;
                }
                depth--;
                continue;
            }
        } else {
            if (equal(t, "(")) {
                paren_depth++;
                continue;
            }
            if (equal(t, ")")) {
                if (paren_depth > 0)
                    paren_depth--;
                continue;
            }
            if (equal(t, "[")) {
                depth++;
                continue;
            }
            if (equal(t, "]")) {
                if (depth == 0 && paren_depth == 0) {
                    if (t->next && equal(t->next, "]"))
                        attr_end = t->next->next;
                    break;
                }
                if (depth > 0)
                    depth--;
                continue;
            }
        }

        if (depth != 0 || paren_depth != 0)
            continue;
        if (equal(t, ","))
            continue;

        // `ns::name` or a bare `name`; the markers are cccc's, so only
        // `cccc::` or no namespace names one.
        Token *ns   = NULL;
        Token *name = t;
        if (is_c23_attr && t->kind == TK_IDENT && equal(t->next, ":") &&
            equal(t->next->next, ":") && t->next->next->next &&
            t->next->next->next->kind != TK_EOF) {
            ns   = t;
            name = t->next->next->next;
        }
        bool ours = !ns || equal(ns, "cccc");
        if (ours && equal(name, "macro"))
            error_tok(vm, name,
                      "[[cccc::macro]] is deprecated; use [[cccc::comptime]]");
        const AttrDef *def = name->kind == TK_IDENT || name->kind == TK_KEYWORD
                                 ? lookup_attr(name->loc, name->len)
                                 : NULL;
        AttrMarker     marker = def ? def->marker : ATTR_MARK_NONE;
        if (marker != ATTR_MARK_NONE && !ours)
            error_tok(vm, ns,
                      "'%.*s' is a cccc attribute; write [[cccc::%.*s]]",
                      name->len, name->loc, name->len, name->loc);
        Token *args =
            name->next && equal(name->next, "(") ? name->next->next : NULL;
        switch (marker) {
            case ATTR_MARK_COMPTIME:
                is_comptime_kind = true;
                read_macro_attr_options(vm, name, &attribute_names,
                                        &syntax_name, &is_reader, &operators,
                                        &pragmas);
                break;
            case ATTR_MARK_TEST:
                is_test_kind = true;
                if (args)
                    parse_test_args(vm, &args, &ta);
                break;
            case ATTR_MARK_TEST_SETUP:
            case ATTR_MARK_TEST_TEARDOWN:
                if (marker == ATTR_MARK_TEST_TEARDOWN)
                    is_teardown_kind = true;
                else
                    is_setup_kind = true;
                if (args)
                    parse_test_setup_args(
                        vm, &args, &tsa,
                        is_teardown_kind ? "test_teardown" : "test_setup");
                break;
            case ATTR_MARK_BUILD:
                is_build_kind = true;
                if (args)
                    read_build_options(vm, args, &build_is_default);
                break;
            case ATTR_MARK_NONE:
                break;
        }
        // Skip the name (and its namespace) so a name inside the arguments
        // is not read as an attribute.
        t = name;
    }

    // Further [[cccc::comptime(...)]] groups on the same definition, with any
    // other attributes between them.
    for (Token *group = attr_end; is_comptime_kind && group;) {
        Token *end = skip_attr_group(group);
        if (end == group)
            break;
        Token *more = find_cccc_attr(group, end, "comptime");
        if (more) {
            read_macro_attr_options(vm, more, &attribute_names, &syntax_name,
                                    &is_reader, &operators, &pragmas);
            attr_end = end;
        }
        group = end;
    }

    // A plain operator attribute on a marked function would bind nothing at
    // run time.
    Token *plain = find_in_attr_groups(tok, "operator");
    if (plain &&
        (is_comptime_kind || find_in_attr_groups(tok, "comptime")))
        error_tok(vm, plain, OPERATOR_ON_COMPTIME);

    // Only act on a positive comptime/test/setup/teardown/build match.
    if ((!is_comptime_kind && !is_test_kind && !is_setup_kind &&
         !is_teardown_kind && !is_build_kind) ||
        !attr_end)
        return false;

    // a `[[cccc::comptime]]`/`__attribute__((comptime))` declaration
    // (function or variable, body or bodyless) is cccc-only syntax -- its
    // extraction below removes it from the normal token stream entirely,
    // and any comptime *body* can reference reflection-API constructs
    // (Obj/MakeFunction/GetType/...) with no meaning to a host compiler.
    // Unlike block-level marking (an include in a comptime block,
    // marked where the *directive* is written), there was previously no
    // marking at all for this attribute form, so a header reached only via
    // a plain `#include` -- never routed -- but containing its own
    // `[[cccc::comptime]]` declarations replayed verbatim into a native build
    // output, and the host compiler choked on the comptime-only body text
    // past the (harmlessly ignored) unknown-attribute warning. `[[cccc::
    // test]]`/`build`/etc are deliberately not marked here -- those leave
    // an ordinary, portable function definition in the token stream (only
    // the attribute itself is stripped elsewhere), so replaying their
    // header verbatim is safe. tok->file, not attr_end->file: the
    // attribute's own opening token is where this declaration was
    // *written*, same granularity already uses.
    if (is_comptime_kind && tok->file &&
        !is_private_header_tag(tok->file->name))
        cc_mark_cccc_only_file(vm, tok->file->name);

    // [[cccc::comptime]] typedef...; -- a typedef is neither a
    // function nor a variable. Drop the attribute and let the typedef
    // itself flow through unchanged; it needs no comptime handling at all.
    // Must run before the function/variable probe below: that probe matches
    // on bare "ident (" token shape, which a function-pointer typedef's
    // declarator (e.g. `typedef int (*fn_t)(int);`) satisfies by accident
    // (on the leading `int (`), misrouting it into extract_macro_function
    // or extract_comptime_var.
    const char *option = pragmas ? "pragma" : is_reader ? "reader" : "syntax";
    bool needs_function = syntax_name || pragmas;
    if (needs_function && starts_with_typedef(attr_end))
        error_tok(vm, tok, "%s(...) needs a function definition", option);
    if (operators && starts_with_typedef(attr_end))
        error_tok(vm, tok, "operator(...) needs a function definition");
    if (is_comptime_kind && starts_with_typedef(attr_end)) {
        *tok_ptr = attr_end;
        return true;
    }

    // Probe what follows attr_end: function or variable?
    Token *comptime_decl_name_tok = declared_function_name(attr_end);
    bool   looks_like_function    = comptime_decl_name_tok != NULL;
    // a bodyless declaration (`ident (...)` reaches ";" with no "{")
    // must not be routed into extract_macro_function -- that scans forward
    // past the ";" hunting for a "{", swallowing whatever follows and
    // corrupting downstream prototype extraction (the original crash). It's
    // a no-op: compile_all_macros already emits prototypes for every
    // captured comptime function before any definition, so a forward
    // declaration is never needed for comptime-to-comptime calls.
    bool is_bodyless_comptime_decl = is_comptime_kind && looks_like_function &&
                                     !probe_function_definition(attr_end);

    // [[cccc::test]] / __attribute__((test)): record the function name, strip
    // the attribute, keep the function definition in the normal compilation
    // stream.
    if (is_test_kind) {
        Token *probe = declared_function_name(attr_end);
        if (!probe)
            error_tok(vm, tok, "a test must be a function");
        else {
            TestFnRecord *rec = calloc(1, sizeof(TestFnRecord));
            rec->file         = probe->file;
            rec->name         = strndup(probe->loc, probe->len);
            rec->display_name = ta.test_name ? strdup(ta.test_name) : NULL;
            // Suite: explicit attribute arg takes priority, then active
            // pragma suite
            const char *s =
                ta.suite_name ? ta.suite_name : vm->compiler.test.current_suite;
            rec->suite     = s ? strdup(s) : NULL;
            rec->error_pat = ta.error_pat ? strdup(ta.error_pat) : NULL;
            rec->error_pat_negate = ta.error_pat_negate;
            rec->expect_compile_error =
                ta.expect_compile_error && !ta.error_pat;
            if (ta.expect_compile_error && ta.error_pat)
                warn_tok(vm, probe, CCCC_WARN_ATTRIBUTES,
                         "expect_compile_error= is redundant when error= "
                         "is also set; ignored");
            rec->timeout_ms = ta.timeout_ms;
            if (ta.error_pat && ta.error_count_op != CMP_NONE) {
                rec->expect_errors  = ta.error_count;
                rec->error_count_op = ta.error_count_op;
            } else if (ta.error_pat && ta.error_count > 0) {
                rec->expect_errors  = ta.error_count;
                rec->error_count_op = CMP_EQ;
            }
            rec->ret_kind = ta.ret_kind;
            rec->ret_op   = (ta.ret_kind != RET_NONE) ? ta.ret_op : CMP_EQ;
            rec->ret_epsilon = ta.ret_epsilon_val;
            if (ta.ret_kind == RET_PENDING)
                rec->ret_expr = ta.ret_expr;
            else if (ta.ret_kind == RET_STR)
                rec->ret_expect.ret_str =
                    ta.ret_str_val ? strdup(ta.ret_str_val) : NULL;
            else if (ta.ret_kind == RET_STRUCT) {
                // Ownership of the heap-allocated fields/text is
                // transferred here.
                rec->ret_expect.ret_fields = ta.ret_fields;
                rec->ret_struct_text       = ta.ret_struct_text;
                rec->ret_lit_tok           = ta.ret_lit_tok;
                rec->ret_type_tok          = ta.ret_type_tok;
            }
            rec->expect_exit_code = ta.exit_code_val;
            // Link into the list before cc_parse_test_flags so that
            // the VM cleanup loop frees the record if error_tok longjmps.
            rec->next             = vm->compiler.test.test_fns;
            vm->compiler.test.test_fns = rec;
            if (ta.flags) {
                rec->test_flags         = strdup(ta.flags);
                CcTestFlagsDelta _delta = {0};
                cc_parse_test_flags(vm, probe, ta.flags, rec->name,
                                    &_delta);
                rec->test_flags_or           = _delta.or_bits;
                rec->test_flags_mask         = _delta.set_mask;
                rec->test_warn_or            = _delta.warn_or;
                rec->test_warn_mask          = _delta.warn_mask;
                rec->test_warn_errors_or     = _delta.warn_errors_or;
                rec->test_warn_errors_mask   = _delta.warn_errors_mask;
                rec->test_warn_as_errors     = _delta.warn_as_errors;
                rec->test_warn_as_errors_set = _delta.warn_as_errors_set;
                rec->test_ffi_allow          = _delta.ffi_allow;
                rec->test_ffi_allow_count    = _delta.ffi_allow_count;
                _delta.ffi_allow             = NULL;
                _delta.ffi_allow_count       = 0;
            }
            rec->expect_stderr =
                ta.expect_stderr ? strdup(ta.expect_stderr) : NULL;
            rec->reject_stderr =
                ta.reject_stderr ? strdup(ta.reject_stderr) : NULL;
            rec->expect_stdout =
                ta.expect_stdout ? strdup(ta.expect_stdout) : NULL;
            rec->reject_stdout =
                ta.reject_stdout ? strdup(ta.reject_stdout) : NULL;
            if (ta.exit_code_val >= 0 && ta.error_pat) {
                warn_tok(vm, probe, CCCC_WARN_ATTRIBUTES,
                         "exit_code= and error= are mutually exclusive; "
                         "error= ignored");
                rec->error_pat = NULL;
            }
            if (ta.exit_code_val >= 0 && ta.ret_kind != RET_NONE)
                error_tok(vm, probe,
                          "exit_code= and return= are mutually "
                          "exclusive");
        }
        *tok_ptr = attr_end;
        return true;
    }

    // [[cccc::test_setup]] / [[cccc::test_teardown]] / __attribute__ bare
    // forms: record the hook, keep the function in the normal compilation token
    // stream.
    if (is_setup_kind || is_teardown_kind) {
        Token *probe = declared_function_name(attr_end);
        if (!probe)
            error_tok(vm, tok, "a test hook must be a function");
        else {
            TestSetupRecord *rec = calloc(1, sizeof(TestSetupRecord));
            rec->file            = probe->file;
            rec->fn_name         = strndup(probe->loc, probe->len);
            rec->name_pat    = tsa.name_pat ? strdup(tsa.name_pat) : NULL;
            rec->suite       = tsa.suite ? strdup(tsa.suite) : NULL;
            rec->once        = tsa.once;
            rec->is_teardown = is_teardown_kind;
            rec->inherit     = tsa.inherit;
            rec->next        = vm->compiler.test.test_setups;
            vm->compiler.test.test_setups = rec;
        }
        *tok_ptr = attr_end;
        return true;
    }

    // [[cccc::build]] / @build / @build("default"): record the factory
    // function; the runner finds and invokes it by name. The function stays in
    // the normal compilation stream.
    if (is_build_kind) {
        Token *probe = declared_function_name(attr_end);
        if (probe) {
            BuildTargetFnRecord *rec = calloc(1, sizeof(BuildTargetFnRecord));
            rec->name                = strndup(probe->loc, probe->len);
            rec->is_default          = build_is_default;
            rec->next                = vm->compiler.test.build_target_fns;
            vm->compiler.test.build_target_fns = rec;
        }
        *tok_ptr = attr_end;
        return true;
    }

    // Route to function or variable extraction.
    if (emit_scan)
        return false; // comptime/macro extraction invalid inside emit blocks

    // The probes above scan forward for a name, past a block or punctuator.
    Token *decl = attr_end;
    while (skip_attr_group(decl) != decl)
        decl = skip_attr_group(decl);
    // `f(1);` is a call, not a bodyless function declaration.
    bool is_call = is_bodyless_comptime_decl && comptime_decl_name_tok == decl;
    if (decl->kind != TK_IDENT || starts_statement(decl) || is_call)
        error_tok(vm, decl, "[[cccc::comptime]]: expected a declaration");

    if (is_bodyless_comptime_decl) {
        // Record the name (for the never-defined check in compile_all_macros)
        // and drop the ENTIRE declaration, attribute included -- comptime
        // functions are never real Objs/symbols, so a leftover plain
        // prototype serves no purpose in the token stream. Worse, leaving
        // it in place is actively unsafe: scan_and_execute_global_calls'
        // "file-scope macro call" heuristic matches purely on token shape
        // (IDENT "(" ... ")" ";") and cannot tell a parameter list from call
        // arguments, so `int is_odd(int n);` would be misread as a
        // zero-context call to the comptime function `is_odd` and executed.
        if (needs_function)
            error_tok(vm, tok, "%s(...) needs a function definition", option);
        if (operators)
            error_tok(vm, tok, "operator(...) needs a function definition");
        if (comptime_decl_name_tok) {
            ComptimeDeclRecord *rec     = calloc(1, sizeof(ComptimeDeclRecord));
            rec->name                   = strndup(comptime_decl_name_tok->loc,
                                                  comptime_decl_name_tok->len);
            rec->tok                    = comptime_decl_name_tok;
            rec->next                   = vm->compiler.comptime.comptime_decls;
            vm->compiler.comptime.comptime_decls = rec;
        }
        Token *decl_end = attr_end;
        while (decl_end && decl_end->kind != TK_EOF && !equal(decl_end, ";")) {
            Token *past = skip_brace_group(decl_end);
            decl_end    = past != decl_end ? past : decl_end->next;
        }
        *tok_ptr =
            decl_end && decl_end->kind != TK_EOF ? decl_end->next : decl_end;
        return true;
    }

    if (needs_function && !looks_like_function)
        error_tok(vm, tok, "%s(...) needs a function definition", option);
    if (operators && !looks_like_function)
        error_tok(vm, tok, "operator(...) needs a function definition");
    if (looks_like_function) {
        if (syntax_name)
            register_syntax_macro(vm, syntax_name, comptime_decl_name_tok,
                                  is_reader);
        if (pragmas)
            register_pragmas(vm, pragmas, comptime_decl_name_tok);
        *tok_ptr = extract_macro_function(vm, attr_end, true, attribute_names);
        *tok_ptr = operator_bind_tokens(vm, operators, comptime_decl_name_tok,
                                        *tok_ptr);
    } else {
        *tok_ptr = extract_comptime_var(vm, attr_end);
    }
    return true;
}

// Returns true if tok starts a function definition: finds ident( ... ) {
// This is stricter than the look-ahead in try_extract_attr_macro — it requires
// the opening brace to be present, so bare call-statements like foo(); are not
// mistaken for definitions.
static bool probe_function_definition(Token *tok) {
    Token *probe = tok;
    while (probe && probe->kind != TK_EOF) {
        Token *past = skip_declarator_noise(probe);
        if (past != probe) {
            probe = past;
            continue;
        }
        if (equal(probe, ";"))
            return false;
        if (names_function(probe)) {
            // Scan past the parameter list
            Token *p     = probe->next;
            int    depth = 0;
            while (p && p->kind != TK_EOF) {
                if (equal(p, "("))
                    depth++;
                else if (equal(p, ")")) {
                    depth--;
                    if (depth == 0) {
                        p = p->next;
                        break;
                    }
                }
                p = p->next;
            }
            // Skip optional attribute/qualifier tokens then look for {
            while (p && p->kind != TK_EOF && !equal(p, "{") && !equal(p, ";"))
                p = p->next;
            return p && equal(p, "{");
        }
        probe = probe->next;
    }
    return false;
}

// Returns true if tok starts a plain variable/struct declaration (has an
// identifier before = or ; and no function-body brace at depth 0).
static bool probe_var_declaration(Token *tok) {
    while (tok && skip_specifier_group(tok) != tok)
        tok = skip_specifier_group(tok);
    // A file-scope call like foo(); starts with IDENT immediately followed by
    // '('. That is an expression statement, not a declaration — reject it.
    if (tok && tok->kind == TK_IDENT && tok->next && equal(tok->next, "("))
        return false;
    // A prototype (`extern int f(void);`) declares no variable.
    if (declared_function_name(tok))
        return false;
    Token *probe       = tok;
    bool   found_ident = false;
    int    depth       = 0;
    while (probe && probe->kind != TK_EOF) {
        if (equal(probe, "{"))
            depth++;
        else if (equal(probe, "}"))
            depth--;
        else if (depth == 0) {
            if (equal(probe, "=") || equal(probe, ";"))
                return found_ident;
            if (probe->kind == TK_IDENT)
                found_ident = true;
        }
        probe = probe->next;
    }
    return false;
}

// If tok starts a struct/union/enum type definition (no variable after '}'),
// return the token AFTER the closing ';'.  Return NULL otherwise.
// Used to bulk-pass struct type definitions through the comptime block
// handler so individual body tokens never trigger false extractions.
static Token *probe_struct_type_def_end(Token *tok) {
    tok = skip_attr_groups(tok);
    if (!equal(tok, "struct") && !equal(tok, "union") && !equal(tok, "enum"))
        return NULL;
    Token *p = skip_attr_groups(tok->next);
    if (p && p->kind == TK_IDENT)
        p = p->next; // optional tag name
    if (!p || !equal(p, "{"))
        return NULL;
    int d = 0;
    while (p && p->kind != TK_EOF) {
        if (equal(p, "{"))
            d++;
        else if (equal(p, "}")) {
            if (--d == 0) {
                p = p->next;
                break;
            }
        }
        p = p->next;
    }
    if (!p || !equal(p, ";"))
        return NULL; // must end with ';' (no var name)
    return p->next;  // token after ';'
}

// The token after the `;` of a `typedef` or `static_assert` at `tok`, or NULL.
// The block handler passes these through whole: taken a token at a time, a
// later identifier is mistaken for the start of a variable declaration.
static Token *probe_passthrough_decl_end(Token *tok) {
    if (!starts_with_typedef(tok) && !equal(tok, "static_assert") &&
        !equal(tok, "_Static_assert"))
        return NULL;
    Token *p     = tok->next;
    int    paren = 0, bracket = 0, brace = 0;
    while (p && p->kind != TK_EOF) {
        if (equal(p, "("))
            paren++;
        else if (equal(p, ")"))
            paren--;
        else if (equal(p, "["))
            bracket++;
        else if (equal(p, "]"))
            bracket--;
        else if (equal(p, "{"))
            brace++;
        else if (equal(p, "}"))
            brace--;
        else if (paren == 0 && bracket == 0 && brace == 0 && equal(p, ";"))
            return p->next;
        p = p->next;
    }
    return NULL;
}

// Inside a #pragma cccc comptime begin...end block, try to intercept an
// unannotated function definition or variable declaration and extract it
// as an implicit [[cccc::comptime]] entity.  Called from preprocess2 AFTER
// the _Pragma check so _Pragma tokens are never mis-routed.
// Returns true and advances *tok_ptr past the extracted definition on match.
// The caller has already passed through type definitions, typedefs and
// static_asserts.
static bool try_extract_comptime_block_decl(VirtualMachine *vm,
                                            Token         **tok_ptr) {
    Token *tok = *tok_ptr;

    // A bare block is left for the parser to reject.
    if (equal(tok, "{") || equal(tok, "}"))
        return false;

    if (probe_function_definition(tok)) {
        *tok_ptr = extract_macro_function(vm, tok, true, (StringArray){0});
        return true;
    }
    if (probe_var_declaration(tok)) {
        *tok_ptr = extract_comptime_var(vm, tok);
        return true;
    }
    return false;
}

// The token after the declaration at `tok`: a function definition ends at its
// closing brace, anything else at its `;`.
Token *cc_decl_end(Token *tok) {
    Token *end = probe_struct_type_def_end(tok);
    if (!end)
        end = probe_passthrough_decl_end(tok);
    if (end)
        return end;
    bool fn    = probe_function_definition(tok);
    int  depth = 0;
    Token *p;
    for (p = tok; p->kind != TK_EOF; p = p->next) {
        if (p != tok && depth == 0 && is_hash(p))
            return p;
        if (equal(p, "(") || equal(p, "[") || equal(p, "{"))
            depth++;
        else if (equal(p, ")") || equal(p, "]") || equal(p, "}")) {
            if (--depth < 0)
                return p == tok ? p->next : p;
            if (depth == 0 && fn && equal(p, "}"))
                return p->next;
        } else if (depth == 0 && equal(p, ";"))
            return p->next;
    }
    return p;
}

static void queue_comptime_entry(VirtualMachine *vm, ComptimeKind kind,
                                 const char *text_or_name, const File *from) {
    ComptimeQueue *q = &vm->compiler.comptime_pending_includes;
    if (q->len == q->capacity) {
        q->capacity = q->capacity ? q->capacity * 2 : 8;
        q->data     = realloc(q->data, (size_t)q->capacity * sizeof *q->data);
        if (!q->data)
            error("out of memory queueing comptime code");
    }
    char        resolved[PATH_MAX];
    const char *source =
        realpath(from->name, resolved) ? resolved : from->name;
    bool              text   = kind == CC_QUEUED_TEXT;
    ComptimeCtxEntry *block  = ctx_top(vm);
    bool              scoped = block && block->scoped;
    // A directive reads no macro, so it needs no table of its own: a block's
    // `#define` takes the one from before the block, a file's `#undef` that of
    // the input's last entry.
    HashMap *macros = NULL;
    if (scoped && text && !strncmp(text_or_name, "#define", 7))
        macros = block->outer;
    else if (!scoped && text && !strncmp(text_or_name, "#undef", 6))
        for (int i = q->len - 1; i >= 0 && !macros; i--)
            if (q->data[i].input == vm->compiler.comptime.cur_input)
                macros = q->data[i].macros;
    if (!macros)
        macros = macro_view(vm);
    q->data[q->len++] = (ComptimeText){
        .kind   = kind,
        .text   = text ? (char *)text_or_name : NULL,
        .name   = text ? NULL : text_or_name,
        .macros = macros,
        .outer  = scoped ? block->outer : macros,
        .source = arena_strndup(vm, source, (int)strlen(source)),
        .input  = vm->compiler.comptime.cur_input};
}

// A file's `#undef` ends what comptime code defined too, so the comptime pass
// reads it once the input has queued anything.
static void queue_file_undef(VirtualMachine *vm, Token *name) {
    ComptimeQueue    *q     = &vm->compiler.comptime_pending_includes;
    ComptimeCtxEntry *block = ctx_top(vm);
    if (vm->compiler.comptime.in_macro_mode ||
        (block && block->type == CTX_COMPTIME) || name->file->is_system_header ||
        name->file->is_cccc_api)
        return;
    for (int i = q->len - 1; i >= 0; i--)
        if (q->data[i].input == vm->compiler.comptime.cur_input) {
            queue_comptime_entry(
                vm, CC_QUEUED_TEXT,
                arena_format(vm, "#undef %.*s", name->len, name->loc),
                name->file);
            return;
        }
}

// Queues the source text of [first, end) for the comptime pass, keeping its
// file and line for diagnostics.
static void queue_comptime_text(VirtualMachine *vm, Token *first, Token *end) {
    // From the `@name` that `first` was made from.
    while (tok_rare(first)->src_site)
        first = tok_rare(first)->src_site;
    Token *last = first;
    while (last->next != end && last->next->kind != TK_EOF)
        last = last->next;
    char *text = arena_strndup(vm, first->loc,
                               last->loc + last->len - first->loc);
    char *entry =
        arena_format(vm, "#line %d \"%s\"\n%s", first->line_no + first->file->line_delta,
                     first->file->display_name, text);
    queue_comptime_entry(vm, CC_QUEUED_TEXT, entry, first->file);
}

// A token of a comptime block in a source file: a function or variable becomes
// comptime code, any other declaration goes to the comptime pass as text. A
// file-scope call (`gen();`) and a stray brace stay in the stream: the call
// expands there, the brace is left for the parser to reject.
static bool capture_block_token(VirtualMachine *vm, Token **tok_ptr,
                                Token **passthrough_end) {
    Token *tok = *tok_ptr;
    if (equal(tok, "{") || equal(tok, "}") || equal(tok, "_Pragma"))
        return false;
    if (!probe_struct_type_def_end(tok) &&
        !probe_passthrough_decl_end(tok) &&
        try_extract_comptime_block_decl(vm, tok_ptr))
        return true;
    if (tok->kind == TK_IDENT && equal(tok->next, "(")) {
        *passthrough_end = cc_decl_end(tok);
        return false;
    }
    Token *end = cc_decl_end(tok);
    queue_comptime_text(vm, tok, end);
    *tok_ptr = end;
    return true;
}

// Handle #pragma GCC diagnostic <action> ["-Wname"]
// Returns the token after the consumed pragma line.
static Token *handle_gcc_diagnostic(VirtualMachine *vm, Token *tok) {
    if (equal(tok, "push")) {
        // Grow the stack if needed
        if (vm->compiler.diag_stack_depth >= vm->compiler.diag_stack_cap) {
            int new_cap = vm->compiler.diag_stack_cap
                              ? vm->compiler.diag_stack_cap * 2
                              : 4;
            vm->compiler.diag_stack_warnings = realloc(
                vm->compiler.diag_stack_warnings, sizeof(uint64_t) * new_cap);
            vm->compiler.diag_stack_werror = realloc(
                vm->compiler.diag_stack_werror, sizeof(uint64_t) * new_cap);
            vm->compiler.diag_stack_cap = new_cap;
        }
        int d                               = vm->compiler.diag_stack_depth++;
        vm->compiler.diag_stack_warnings[d] = vm->compiler.warnings;
        vm->compiler.diag_stack_werror[d]   = vm->compiler.warning_errors;
        return skip_line(vm, tok->next);
    }

    if (equal(tok, "pop")) {
        if (vm->compiler.diag_stack_depth <= 0) {
            warn_tok(vm, tok, CCCC_WARN_CPP,
                     "#pragma GCC diagnostic pop with no matching push");
        } else {
            int d                       = --vm->compiler.diag_stack_depth;
            vm->compiler.warnings       = vm->compiler.diag_stack_warnings[d];
            vm->compiler.warning_errors = vm->compiler.diag_stack_werror[d];
        }
        return skip_line(vm, tok->next);
    }

    // ignore / warning / error — next token must be a string literal "-Wname"
    bool do_ignore  = equal(tok, "ignore") || equal(tok, "ignored");
    bool do_warning = equal(tok, "warning");
    bool do_error   = equal(tok, "error");

    if (do_ignore || do_warning || do_error) {
        Token *action_tok = tok;
        tok               = tok->next;
        // Expect a string token like "-Wunused"
        if (!tok || tok->kind != TK_STR || tok->at_bol) {
            warn_tok(vm, action_tok, CCCC_WARN_CPP,
                     "#pragma GCC diagnostic: expected warning option string");
            return skip_line(vm, tok ? tok : action_tok);
        }
        // tok->str holds the unescaped string contents (no quotes).
        const char *s = tok_lit(tok)->str;

        // Must start with "-W"
        if (!s || s[0] != '-' || s[1] != 'W') {
            warn_tok(vm, tok, CCCC_WARN_CPP,
                     "#pragma GCC diagnostic: option must begin with '-W'");
            return skip_line(vm, tok->next);
        }

        // Extract the warning name (strip leading "-W")
        char name[256];
        int  namelen = (int)strlen(s) - 2;
        if (namelen <= 0 || namelen >= (int)sizeof(name)) {
            warn_tok(vm, tok, CCCC_WARN_CPP,
                     "#pragma GCC diagnostic: malformed warning option '%s'",
                     s);
            return skip_line(vm, tok->next);
        }
        memcpy(name, s + 2, namelen);
        name[namelen] = '\0';

        uint64_t mask = cccc_warning_mask_for_name(name);
        if (!cccc_warning_is_known(name)) {
            // Suppress the "unknown warning" diagnostic when compiling a system
            // header: they routinely suppress Clang-specific warnings that
            // CCCC does not recognise, and these would just be noise.
            bool in_sys = tok->file && tok->file->is_system_header;
            if (!in_sys)
                warn_tok(
                    vm, tok, CCCC_WARN_CPP,
                    "#pragma GCC diagnostic: unknown warning option '-W%s'",
                    name);
            return skip_line(vm, tok->next);
        }

        if (do_ignore) {
            vm->compiler.warnings       &= ~mask;
            vm->compiler.warning_errors &= ~mask;
        } else if (do_warning) {
            vm->compiler.warnings       |= mask;
            vm->compiler.warning_errors &= ~mask;
        } else { // do_error
            vm->compiler.warnings       |= mask;
            vm->compiler.warning_errors |= mask;
        }
        return skip_line(vm, tok->next);
    }

    warn_tok(vm, tok, CCCC_WARN_CPP,
             "#pragma GCC diagnostic: unknown action '%.*s'", tok->len,
             tok->loc);
    return skip_line(vm, tok->next);
}

// Reads an integer literal token's text into *out. Returns false if tok is
// not a numeric token or contains non-digit characters.
static bool pragma_config_read_int(Token *tok, long *out) {
    if (!tok || (tok->kind != TK_PP_NUM && tok->kind != TK_NUM))
        return false;
    char   buf[32];
    size_t n = tok->len < sizeof(buf) - 1 ? tok->len : sizeof(buf) - 1;
    memcpy(buf, tok->loc, n);
    buf[n] = '\0';
    char *end;
    long  v = strtol(buf, &end, 10);
    if (end == buf || *end != '\0')
        return false;
    *out = v;
    return true;
}

// Reads a `true`/`false` identifier or `1`/`0` literal.
static bool pragma_config_read_bool(Token *tok, bool *out) {
    if (!tok)
        return false;
    if (tok->kind == TK_IDENT) {
        if (equal(tok, "true") || equal(tok, "false")) {
            *out = equal(tok, "true");
            return true;
        }
        return false;
    }
    long v;
    if (pragma_config_read_int(tok, &v) && (v == 0 || v == 1)) {
        *out = v != 0;
        return true;
    }
    return false;
}

// Sets or clears detector bits, unless the command line named them.
static void pragma_config_set_bits(VirtualMachine *vm, Token *key,
                                   uint32_t bits, bool enable) {
    bits &= ~vm->compiler.cli_flags_mask;
    if (enable && (bits & ~CCCC_BUILT_FLAGS))
        error_tok(vm, key,
                  "#pragma cccc config: '%.*s' is not built into this library",
                  (int)key->len, key->loc);
    if (enable) {
        if ((bits & CCCC_VM_HEAP_TRIGGERS) && !(vm->flags & CCCC_VM_HEAP)) {
            if (vm->compiler.cli_flags_mask & CCCC_VM_HEAP)
                error_tok(vm, key,
                          "#pragma cccc config: '%.*s' needs the VM heap, "
                          "which -V turned off",
                          (int)key->len, key->loc);
            vm->flags |= CCCC_VM_HEAP;
        }
        vm->flags |= bits;
    } else
        vm->flags &= ~bits;
}

// Applies one `key [= value]` of `#pragma cccc config(...)`: `safety = 0..3`,
// or a detector name (`-` spelled `_`) as a bare key or `= true/false`.
static void pragma_config_apply(VirtualMachine *vm, Token *key, Token *value) {
    if (vm->compiler.vm_flags_ignored_in)
        warn_tok(vm, key, CCCC_WARN_IGNORED_FEATURES,
                 "#pragma cccc config(%.*s) has no effect in %s mode "
                 "-- it configures the VM only",
                 (int)key->len, key->loc, vm->compiler.vm_flags_ignored_in);
    if (equal(key, "safety")) {
        long level = 0;
        if (!value || !pragma_config_read_int(value, &level) || level < 0 ||
            level > 3)
            error_tok(
                vm, value ? value : key,
                "#pragma cccc config: 'safety' requires an integer value 0..3");
        if (vm->compiler.vm_flags_ignored_in)
            return;
        uint32_t keep = vm->compiler.cli_flags_mask;
        vm->flags     = (vm->flags & (~(uint32_t)CCCC_SAFETY_DETECTORS | keep));
        pragma_config_set_bits(vm, key, cc_safety_level_bits((int)level), true);
        return;
    }
    uint32_t bits;
    if (!cc_safety_name_bits(key->loc, key->len, true, &bits))
        error_tok(vm, key, "#pragma cccc config: unknown option '%.*s'",
                  (int)key->len, key->loc);
    bool enable = true; // a bare key is `= true`
    if (value && !pragma_config_read_bool(value, &enable))
        error_tok(vm, value,
                  "#pragma cccc config: '%.*s' requires a boolean value "
                  "(true/false)",
                  (int)key->len, key->loc);
    cc_safety_name_bits(key->loc, key->len, enable, &bits);
    if (!vm->compiler.vm_flags_ignored_in)
        pragma_config_set_bits(vm, key, bits, enable);
}

// Parses `config ( key [= value] (, key [= value])* )`; `sub` is the "config"
// token.
static Token *handle_pragma_config(VirtualMachine *vm, Token *sub) {
    Token *p = sub->next;
    if (!p || p->at_bol || !equal(p, "("))
        error_tok(vm, p && !p->at_bol && p->kind != TK_EOF ? p : sub,
                  "expected '(' after '#pragma cccc config'");
    p = p->next;
    if (equal(p, ")"))
        error_tok(vm, p, "#pragma cccc config requires at least one option");
    for (;;) {
        if (!p || p->kind != TK_IDENT)
            error_tok(vm, p && p->kind != TK_EOF ? p : sub,
                      "expected an option name in '#pragma cccc config'");
        Token *key   = p;
        Token *value = NULL;
        p            = p->next;
        if (equal(p, "=")) {
            value = p->next;
            p     = value ? value->next : NULL;
        }
        pragma_config_apply(vm, key, value);
        if (equal(p, ",")) {
            p = p->next;
            continue;
        }
        if (equal(p, ")")) {
            p = p->next;
            break;
        }
        error_tok(vm, p && p->kind != TK_EOF ? p : key,
                  "expected ',' or ')' in '#pragma cccc config'");
    }
    return skip_line(vm, p);
}

// Parses `link ( "name" (, "name")* )` and queues each string for FFI
// library resolution alongside -l/--library. `sub` is the "link" token.
static Token *handle_pragma_link(VirtualMachine *vm, Token *sub) {
    Token *p = sub->next;
    if (!p || p->at_bol || !equal(p, "("))
        error_tok(vm, p && !p->at_bol && p->kind != TK_EOF ? p : sub,
                  "expected '(' after '#pragma cccc link'");
    p = p->next;
    if (equal(p, ")"))
        error_tok(vm, p,
                  "#pragma cccc link requires at least one library name");
    for (;;) {
        if (!p || p->kind != TK_STR)
            error_tok(vm, p && p->kind != TK_EOF ? p : sub,
                      "expected a string literal library name in '#pragma cccc "
                      "link'");
        bool queued = false;
        for (int i = 0; i < vm->compiler.pragma_link_libs.len; i++)
            queued |= !strcmp(vm->compiler.pragma_link_libs.data[i],
                              tok_lit(p)->str);
        if (!queued)
            strarray_push(&vm->compiler.pragma_link_libs,
                          strdup(tok_lit(p)->str));
        p = p->next;
        if (equal(p, ",")) {
            p = p->next;
            continue;
        }
        if (equal(p, ")")) {
            p = p->next;
            break;
        }
        error_tok(vm, p && p->kind != TK_EOF ? p : sub,
                  "expected ',' or ')' in '#pragma cccc link'");
    }
    return skip_line(vm, p);
}

// Copies a token's raw text into a malloc'd, NUL-terminated buffer -- unlike
// arena_strndup, this is individually freeable, matching pack_stack_names'
// own malloc/free lifetime (freed alongside pack_stack in src/core/vm.c, or
// individually on pack(pop, ident)/pack(pop)).
static char *dup_tok_text(Token *tok) {
    char *s = malloc(tok->len + 1);
    memcpy(s, tok->loc, tok->len);
    s[tok->len] = '\0';
    return s;
}

// Reads and validates a `#pragma pack` alignment argument: an integer power
// of two in [1,16], matching GCC/MSVC's own accepted range. error_tok's on
// anything else -- silently clamping or ignoring an out-of-range value would
// recreate the exact "accepted, not honoured" bug class exists to fix.
static int read_pack_align(VirtualMachine *vm, Token *tok) {
    long v;
    if (!pragma_config_read_int(tok, &v) || v <= 0 || v > 16 ||
        (v & (v - 1)) != 0)
        error_tok(vm, tok,
                  "#pragma pack: alignment must be a power of two between 1 "
                  "and 16");
    return (int)v;
}


// Parses `pack(N)`, `pack()`, `pack(push[, ident][, N])`, and
// `pack(pop[, ident])` -- the GCC/MSVC-compatible subset. `tok` is
// the "pack" token itself. Unlike the previous behavior (accepted, parsed,
// silently never honoured -- native.md's own prior claim), any other form
// is a hard error rather than a silent fallthrough to "unknown pragma
// ignored", which would just recreate the same bug under a narrower name.
static Token *handle_pragma_pack(VirtualMachine *vm, Token *tok) {
    Token *p = tok->next;
    if (!p || p->at_bol || !equal(p, "("))
        error_tok(vm, p && !p->at_bol && p->kind != TK_EOF ? p : tok,
                  "expected '(' after '#pragma pack'");
    p = p->next;

    if (equal(p, ")")) {
        vm->compiler.pack_cur = 0;
        return skip_line(vm, p->next);
    }

    if (equal(p, "push") || equal(p, "pop")) {
        bool is_push     = equal(p, "push");
        p                = p->next;
        Token *name_tok  = NULL;
        Token *align_tok = NULL;
        if (equal(p, ",")) {
            p = p->next;
            if (p && p->kind == TK_IDENT) {
                name_tok = p;
                p        = p->next;
                if (is_push && equal(p, ",")) {
                    align_tok = p->next;
                    p         = align_tok ? align_tok->next : NULL;
                }
            } else if (is_push) {
                align_tok = p;
                p         = p ? p->next : NULL;
            } else {
                error_tok(vm, p && p->kind != TK_EOF ? p : tok,
                          "expected an identifier after '#pragma pack(pop,'");
            }
        }
        if (!equal(p, ")"))
            error_tok(vm, p && p->kind != TK_EOF ? p : tok,
                      "expected ')' in '#pragma pack'");

        if (is_push) {
            if (vm->compiler.pack_stack_depth >= vm->compiler.pack_stack_cap) {
                int new_cap = vm->compiler.pack_stack_cap
                                  ? vm->compiler.pack_stack_cap * 2
                                  : 4;
                vm->compiler.pack_stack =
                    realloc(vm->compiler.pack_stack, sizeof(int) * new_cap);
                vm->compiler.pack_stack_names = realloc(
                    vm->compiler.pack_stack_names, sizeof(char *) * new_cap);
                vm->compiler.pack_stack_cap = new_cap;
            }
            int d                      = vm->compiler.pack_stack_depth++;
            vm->compiler.pack_stack[d] = vm->compiler.pack_cur;
            vm->compiler.pack_stack_names[d] =
                name_tok ? dup_tok_text(name_tok) : NULL;
            if (align_tok)
                vm->compiler.pack_cur = read_pack_align(vm, align_tok);
        } else { // pop
            if (vm->compiler.pack_stack_depth <= 0) {
                error_tok(vm, tok, "#pragma pack(pop) with no matching push");
            } else if (name_tok) {
                int idx = -1;
                for (int i = vm->compiler.pack_stack_depth - 1; i >= 0; i--) {
                    char *n = vm->compiler.pack_stack_names[i];
                    if (n && (int)strlen(n) == name_tok->len &&
                        strncmp(n, name_tok->loc, name_tok->len) == 0) {
                        idx = i;
                        break;
                    }
                }
                if (idx < 0)
                    error_tok(vm, name_tok,
                              "#pragma pack(pop, ...): no matching "
                              "'#pragma pack(push, ...)' with this name");
                vm->compiler.pack_cur = vm->compiler.pack_stack[idx];
                for (int i = vm->compiler.pack_stack_depth - 1; i >= idx; i--)
                    free(vm->compiler.pack_stack_names[i]);
                vm->compiler.pack_stack_depth = idx;
            } else {
                int d                 = --vm->compiler.pack_stack_depth;
                vm->compiler.pack_cur = vm->compiler.pack_stack[d];
                free(vm->compiler.pack_stack_names[d]);
            }
        }
        return skip_line(vm, p->next);
    }

    // pack(N)
    int n = read_pack_align(vm, p);
    p     = p->next;
    if (!equal(p, ")"))
        error_tok(vm, p && p->kind != TK_EOF ? p : tok,
                  "expected ')' in '#pragma pack'");
    vm->compiler.pack_cur = n;
    return skip_line(vm, p->next);
}

// Dispatch the body of a #pragma directive or a _Pragma() operator.
// tok is the first content token (after "#pragma" / after the destringized
// string).
// A Quote() template is parsed without preprocessing, so `_Pragma` cannot
// take effect in it.
void cc_reject_pragma_operators(VirtualMachine *vm, Token *toks) {
    for (Token *tok = toks; tok->kind != TK_EOF; tok = tok->next)
        if (equal(tok, "_Pragma"))
            error_tok(vm, tok, "_Pragma is not supported in a Quote template");
}

// Built-in pragma handlers. `tok` is the first token after `#pragma`, `name` the
// directive's own name (`tok` itself outside a namespace).
static Token *pragma_once(VirtualMachine *vm, Token *tok, Token *name) {
    // Canonicalize identically to include_file()'s lookup key
    // (pragma_once_key) so a header pragma-onced under one path spelling
    // is still recognized when reached under another in the same TU.
    hashmap_put(&vm->compiler.pragma_once,
                pragma_once_key(vm, tok->file->name), (void *)1);
    return skip_line(vm, tok->next);
}

static Token *pragma_removed(VirtualMachine *vm, Token *tok, Token *name) {
    error_tok(vm, tok,
              "#pragma %.*s is no longer supported; use "
              "[[cccc::comptime]] or __attribute__((comptime))",
              name->len, name->loc);
}

// Drops the line; also what an unrecognised pragma gets.
static Token *pragma_ignored(VirtualMachine *vm, Token *tok, Token *name) {
    do {
        tok = tok->next;
    } while (!tok->at_bol && tok->kind != TK_EOF);
    return tok;
}

static Token *pragma_diagnostic(VirtualMachine *vm, Token *tok, Token *name) {
    return handle_gcc_diagnostic(vm, name->next);
}

static Token *pragma_pack(VirtualMachine *vm, Token *tok, Token *name) {
    return handle_pragma_pack(vm, tok);
}

const char *cccc_stdc_name(int kind) {
    static const char *const names[] = {"FP_CONTRACT", "FENV_ACCESS",
                                        "CX_LIMITED_RANGE"};
    return names[kind];
}

static void push_pending_pragma(VirtualMachine *vm, const char *text) {
    PendingPragma  *p = arena_alloc(&vm->compiler.parser_arena, sizeof *p);
    p->text           = text;
    PendingPragma **tail = &vm->compiler.pending_pragmas;
    while (*tail)
        tail = &(*tail)->next;
    *tail = p;
}

// `#pragma STDC FP_CONTRACT|FENV_ACCESS|CX_LIMITED_RANGE ON|OFF|DEFAULT`: at
// file scope the state rides on the tokens (TokenState) and the serializer
// wraps each function defined under it; in a body the pragma waits for the
// next token and the parser leaves a marker statement where it was.
static Token *pragma_stdc(VirtualMachine *vm, Token *tok, Token *name) {
    (void)tok;
    int kind = 0;
    while (kind < CCCC_STDC_COUNT && !equal(name, cccc_stdc_name(kind)))
        kind++;
    Token *p = name->next;
    int    state;
    if (p->at_bol || p->kind == TK_EOF)
        error_tok(vm, name, "expected ON, OFF or DEFAULT after '#pragma STDC %s'",
                  cccc_stdc_name(kind));
    if (equal(p, "ON"))
        state = CCCC_STDC_ON;
    else if (equal(p, "OFF"))
        state = CCCC_STDC_OFF;
    else if (equal(p, "DEFAULT"))
        state = CCCC_STDC_DEFAULT;
    else
        error_tok(vm, p, "expected ON, OFF or DEFAULT after '#pragma STDC %s'",
                  cccc_stdc_name(kind));
    Token *rest = skip_line(vm, p->next);
    // A system header's own pragma governs its own code, not the user's.
    if (name->file && name->file->is_system_header)
        return rest;
    if (vm->compiler.pp_brace_depth > 0) {
        push_pending_pragma(
            vm, arena_format(vm, "STDC %s %.*s", cccc_stdc_name(kind), p->len,
                             p->loc));
        return rest;
    }
    vm->compiler.stdc_cur =
        (unsigned char)((vm->compiler.stdc_cur & ~(3 << (kind * 2))) |
                        (state << (kind * 2)));
    return rest;
}

// `#pragma GCC unroll N`, `clang loop ...`, `unroll`, `nounroll`: a hint for
// the loop after it, kept where it was written.
static Token *pragma_loop_hint(VirtualMachine *vm, Token *tok, Token *name) {
    Token *end = name;
    while (end->kind != TK_EOF && !(end != name && end->at_bol))
        end = end->next;
    if (vm->compiler.pp_brace_depth == 0)
        error_tok(vm, name,
                  "a loop pragma applies to the loop after it, so it belongs "
                  "inside a function");
    if (!(name->file && name->file->is_system_header)) {
        char  *text = NULL;
        size_t len  = 0;
        FILE  *f    = open_memstream(&text, &len);
        cc_print_token_run(f, tok, end);
        fclose(f);
        push_pending_pragma(vm, arena_strdup(vm, text));
        free(text);
    }
    return end;
}

const char *cccc_visibility_name(int kind) {
    static const char *const names[] = {NULL, "default", "hidden", "internal",
                                        "protected"};
    return names[kind];
}

// `#pragma GCC visibility push(KIND)` / `pop`: the state rides on the tokens
// (TokenState), and the serializer prints it on each declaration.
static Token *pragma_visibility(VirtualMachine *vm, Token *tok, Token *name) {
    Token *p = name->next;
    if (p->at_bol || p->kind == TK_EOF)
        error_tok(vm, name,
                  "expected 'push' or 'pop' after '#pragma GCC visibility'");
    if (equal(p, "pop")) {
        if (vm->compiler.visibility_depth == 0)
            error_tok(vm, p,
                      "'#pragma GCC visibility pop' with no matching push");
        vm->compiler.visibility_cur =
            vm->compiler.visibility_stack[--vm->compiler.visibility_depth];
        return skip_line(vm, p->next);
    }
    int kind = CCCC_VIS_NONE;
    if (equal(p, "push") && equal(p->next, "(")) {
        for (int k = CCCC_VIS_DEFAULT; k <= CCCC_VIS_PROTECTED; k++)
            if (equal(p->next->next, cccc_visibility_name(k)))
                kind = k;
        if (kind && equal(p->next->next->next, ")")) {
            if (vm->compiler.visibility_depth >=
                vm->compiler.visibility_cap) {
                vm->compiler.visibility_cap =
                    vm->compiler.visibility_cap
                        ? vm->compiler.visibility_cap * 2
                        : 4;
                vm->compiler.visibility_stack =
                    realloc(vm->compiler.visibility_stack,
                            vm->compiler.visibility_cap);
            }
            vm->compiler.visibility_stack[vm->compiler.visibility_depth++] =
                vm->compiler.visibility_cur;
            vm->compiler.visibility_cur = (unsigned char)kind;
            return skip_line(vm, p->next->next->next->next);
        }
    }
    error_tok(vm, p,
              "expected 'push(default|hidden|internal|protected)' or 'pop' "
              "after '#pragma GCC visibility'");
}

static void gcc_opts_append(VirtualMachine *vm, bool is_target,
                            const char *text) {
    PragmaOpt *opt =
        arena_alloc(&vm->compiler.parser_arena, sizeof(PragmaOpt));
    opt->prev                = vm->compiler.gcc_opts_cur;
    opt->is_target           = is_target;
    opt->text                = text;
    vm->compiler.gcc_opts_cur = opt;
}

// `#pragma GCC optimize("O2", ...)` / `target("avx2", ...)`: each string is
// added to the options in effect.
static Token *gcc_option_strings(VirtualMachine *vm, Token *name,
                                 bool is_target) {
    Token *p = name->next;
    if (p->at_bol || !equal(p, "("))
        error_tok(vm, name, "expected '(' after '#pragma GCC %.*s'",
                  name->len, name->loc);
    p = p->next;
    for (;;) {
        char *text = NULL;
        if (p->at_bol || p->kind == TK_EOF)
            error_tok(vm, name, "unterminated '#pragma GCC %.*s'", name->len,
                      name->loc);
        if (p->kind == TK_STR) {
            // Source spelling for optimize; the bare string for target, whose
            // strings are joined into one.
            const char *s = tok_lit(p)->str;
            if (is_target)
                text = arena_strdup(vm, s);
            else
                text = arena_format(vm, "\"%s\"", s);
        } else if (!is_target && (p->kind == TK_NUM || p->kind == TK_PP_NUM)) {
            text = arena_strndup(vm, p->loc, p->len);
        } else {
            error_tok(vm, p, "expected a string%s in '#pragma GCC %.*s'",
                      is_target ? "" : " or a number", name->len, name->loc);
        }
        gcc_opts_append(vm, is_target, text);
        p = p->next;
        if (!p->at_bol && equal(p, ",")) {
            p = p->next;
            continue;
        }
        break;
    }
    if (p->at_bol || !equal(p, ")"))
        error_tok(vm, p, "expected ')' in '#pragma GCC %.*s'", name->len,
                  name->loc);
    return skip_line(vm, p->next);
}

// `#pragma GCC optimize` / `target` / `push_options` / `pop_options` /
// `reset_options`: the options in effect ride on the tokens (TokenState), and
// the serializer prints them on each function defined in the region.
static Token *pragma_gcc_options(VirtualMachine *vm, Token *tok, Token *name) {
    if (equal(name, "optimize") || equal(name, "target"))
        return gcc_option_strings(vm, name, equal(name, "target"));
    if (equal(name, "reset_options")) {
        vm->compiler.gcc_opts_cur = NULL;
        return skip_line(vm, name->next);
    }
    if (equal(name, "pop_options")) {
        if (vm->compiler.gcc_opts_depth == 0)
            error_tok(vm, name,
                      "'#pragma GCC pop_options' with no matching "
                      "push_options");
        vm->compiler.gcc_opts_cur =
            vm->compiler.gcc_opts_stack[--vm->compiler.gcc_opts_depth];
        return skip_line(vm, name->next);
    }
    if (vm->compiler.gcc_opts_depth >= vm->compiler.gcc_opts_cap) {
        vm->compiler.gcc_opts_cap =
            vm->compiler.gcc_opts_cap ? vm->compiler.gcc_opts_cap * 2 : 4;
        vm->compiler.gcc_opts_stack =
            realloc(vm->compiler.gcc_opts_stack,
                    vm->compiler.gcc_opts_cap * sizeof(PragmaOpt *));
    }
    vm->compiler.gcc_opts_stack[vm->compiler.gcc_opts_depth++] =
        vm->compiler.gcc_opts_cur;
    (void)tok;
    return skip_line(vm, name->next);
}

// `#pragma clang attribute push/pop` applies an attribute to every matching
// declaration; a system header's is ignored, a user's is refused.
static Token *pragma_clang_attribute(VirtualMachine *vm, Token *tok,
                                     Token *name) {
    if (!name->file || !name->file->is_system_header)
        error_tok(vm, name,
                  "'#pragma clang attribute' is not supported: write the "
                  "attribute on each declaration");
    (void)tok;
    Token *t = name->next;
    while (t->kind != TK_EOF && !t->at_bol)
        t = t->next;
    return t;
}

static char *resolve_comptime_include_path(VirtualMachine *vm,
                                           Token *start_tok, char *filename,
                                           int filename_len, bool is_dquote);
static void queue_comptime_entry(VirtualMachine *vm, ComptimeKind kind,
                                 const char *text_or_name, const File *from);
static void queue_comptime_include(VirtualMachine *vm, const char *filename,
                                   bool is_dquote, const File *from);

// `#pragma cccc reader NAME "path"`; the tokenizer takes the block form.
static Token *pragma_reader(VirtualMachine *vm, Token *tok, Token *name) {
    Token *reader = name->next;
    if (reader->at_bol || reader->kind != TK_IDENT || reader->next->at_bol ||
        reader->next->kind != TK_STR ||
        (!reader->next->next->at_bol && reader->next->next->kind != TK_EOF))
        error_tok(vm, tok,
                  "expected '#pragma cccc reader NAME \"path\"', or a name "
                  "alone to open a block");
    ComptimeCtxEntry *top = ctx_top(vm);
    if (top && top->type == CTX_EMIT)
        error_tok(vm, tok, "a reader cannot be used in an emit block");

    Token *path     = reader->next;
    char  *filename = arena_strndup(vm, path->loc + 1, path->len - 2);
    char  *resolved = resolve_comptime_include_path(
        vm, tok, filename, path->len - 2, true);
    if (!resolved)
        error_tok(vm, path, "'%s' file not found", filename);
    record_include_edge(vm, tok->file->name, resolved);
    Token *call = cc_reader_file_token(vm, reader, path, resolved);
    call->next  = path->next;
    return call;
}

static Token *pragma_config(VirtualMachine *vm, Token *tok, Token *name) {
    (void)tok;
    return handle_pragma_config(vm, name);
}

static Token *pragma_link(VirtualMachine *vm, Token *tok, Token *name) {
    return handle_pragma_link(vm, name);
}

// The `include` of `#pragma cccc comptime include` or `shared include`, with
// `name` the token before it; else NULL.
static Token *one_line_include(Token *name) {
    Token *after = name->next;
    return after && !after->at_bol && equal(after, "include") ? after : NULL;
}

// An emit block records its directives raw, so a URL `#include` or `#embed`
// would never be fetched.
static void reject_url_in_emit(VirtualMachine *vm, Token *hash) {
    PPDir kind = pp_directive(hash->next);
    if (kind != PP_INCLUDE && kind != PP_EMBED)
        return;
    Token *operand = hash->next->next;
    if (operand->at_bol || (operand->kind != TK_STR && !equal(operand, "<")))
        return;
    if (include_claimed(vm, operand->loc + 1))
        error_tok(vm, operand, "a URL #%s cannot be in an emit block",
                  kind == PP_INCLUDE ? "include" : "embed");
}

static void reject_one_line_include(VirtualMachine *vm, Token *name) {
    Token *include = one_line_include(name);
    if (include)
        error_tok(vm, include,
                  "'#pragma cccc %.*s include' must be a directive of its own, "
                  "outside an emit block",
                  name->len, name->loc);
}

// Queues the whole of a bundled header, whose comptime block is its entire
// body, for the comptime pass, which reads it with the block transparent.
static void queue_file_for_comptime(VirtualMachine *vm, File *file) {
    static const char EMBEDDED[] = "<embedded>/";
    const char       *name       = file->name;
    if (!strncmp(name, EMBEDDED, sizeof EMBEDDED - 1))
        name += sizeof EMBEDDED - 1;
    const char *line = arena_format(vm, "#include <%s>", name);
    ComptimeQueue *q = &vm->compiler.comptime_pending_includes;
    for (int i = 0; i < q->len; i++)
        if (q->data[i].kind == CC_QUEUED_TEXT &&
            q->data[i].input == vm->compiler.comptime.cur_input &&
            !strcmp(q->data[i].text, line))
            return;
    queue_comptime_include(vm, name, false, file);
}

static Token *pragma_comptime(VirtualMachine *vm, Token *tok, Token *name) {
    need_comptime(vm, tok);
    reject_one_line_include(vm, name);
    // The comptime pass reads the text as comptime already.
    if (vm->compiler.comptime.in_macro_mode)
        return skip_line(vm, name->next);
    Token *after = name->next->at_bol ? NULL : name->next;
    if (after && equal(after, "end")) {
        ComptimeCtxEntry *top = ctx_top(vm);
        if (!top || top->type != CTX_COMPTIME || !top->needs_end)
            error_tok(vm, tok,
                      "stray #pragma cccc comptime end without "
                      "matching begin");
        ctx_pop(vm);
        return skip_line(vm, after->next);
    }
    bool              is_begin = after && equal(after, "begin");
    ComptimeCtxEntry *top      = ctx_top(vm);
    if (top && top->type == CTX_COMPTIME)
        error_tok(vm, tok, "#pragma cccc comptime: blocks cannot be nested");
    ctx_push(vm, CTX_COMPTIME, is_begin, tok->file, tok);
    if (tok->file && cc_name_is_cccc_header(tok->file->name) &&
        !cc_name_is_library_header(tok->file->name)) {
        ctx_top(vm)->header_block = true;
        cc_mark_cccc_only_file(vm, tok->file->name);
        queue_file_for_comptime(vm, tok->file);
    } else {
        ctx_top(vm)->outer = macro_view(vm);
        macro_scope_push(vm, hashmap_snapshot(&vm->compiler.macros));
        ctx_top(vm)->scoped = true;
    }
    return skip_line(vm, is_begin ? after->next : name->next);
}

static void expect_begin(VirtualMachine *vm, Token *tok, Token *name) {
    Token *after = name->next;
    if (!after || after->kind == TK_EOF || after->at_bol ||
        !equal(after, "begin"))
        error_tok(vm,
                  after && !after->at_bol && after->kind != TK_EOF ? after
                                                                   : tok,
                  "expected 'begin' or 'end' after '#pragma cccc %.*s'",
                  name->len, name->loc);
}

static Token *pragma_emit(VirtualMachine *vm, Token *tok, Token *name) {
    Token *after = name->next;
    if (after && equal(after, "end")) {
        ComptimeCtxEntry *top = ctx_top(vm);
        if (!top || top->type != CTX_EMIT)
            error_tok(vm, tok,
                      "stray #pragma cccc emit end without matching begin");
        ctx_pop(vm);
        return skip_line(vm, after->next);
    }
    expect_begin(vm, tok, name);
    ComptimeCtxEntry *top = ctx_top(vm);
    if (top && top->type == CTX_EMIT)
        error_tok(vm, tok, "#pragma cccc emit: blocks cannot be nested");
    ctx_push(vm, CTX_EMIT, true, tok->file, tok);
    return skip_line(vm, after->next);
}

static Token *pragma_shared(VirtualMachine *vm, Token *tok, Token *name) {
    need_comptime(vm, tok);
    reject_one_line_include(vm, name);
    Token *after = name->next;
    if (after && equal(after, "end")) {
        ComptimeCtxEntry *top = ctx_top(vm);
        if (!top || top->type != CTX_SHARED)
            error_tok(vm, tok,
                      "stray #pragma cccc shared end without matching begin");
        ctx_pop(vm);
        return skip_line(vm, after->next);
    }
    expect_begin(vm, tok, name);
    if (ctx_top(vm))
        error_tok(vm, tok, "#pragma cccc shared: blocks cannot be nested");
    ctx_push(vm, CTX_SHARED, true, tok->file, tok);
    return skip_line(vm, after->next);
}

static Token *pragma_end(VirtualMachine *vm, Token *tok, Token *name) {
    ComptimeCtxEntry *top = ctx_top(vm);
    if (top && top->type == CTX_COMPTIME && top->needs_end)
        ctx_pop(vm);
    else if (vm->compiler.test.suite_stack_len > 0)
        suite_pop(vm);
    else
        error_tok(vm, tok, "stray #pragma cccc end without matching begin");
    return skip_line(vm, name->next);
}

static Token *pragma_suite(VirtualMachine *vm, Token *tok, Token *name) {
    Token *after = name->next;
    if (equal(after, "begin")) {
        Token *name_tok = after->next;
        if (!name_tok || name_tok->kind != TK_STR || name_tok->at_bol)
            error_tok(vm, after,
                      "#pragma cccc suite begin requires a string name");
        if (tok_lit(name_tok)->str[0] == '\0')
            error_tok(vm, name_tok,
                      "#pragma cccc suite begin requires a non-empty name");
        suite_push(vm, tok_lit(name_tok)->str, tok);
        return skip_line(vm, name_tok->next);
    }
    if (!equal(after, "end"))
        error_tok(vm, after && after->kind != TK_EOF ? after : name,
                  "expected 'begin' or 'end' after '#pragma cccc suite'");
    if (vm->compiler.test.suite_stack_len == 0)
        error_tok(vm, tok,
                  "stray #pragma cccc suite end without matching begin");
    suite_pop(vm);
    return skip_line(vm, after->next);
}

// `ns` is NULL for a pragma outside any namespace.
typedef struct {
    const char *ns, *name;
    Token *(*handle)(VirtualMachine *vm, Token *tok, Token *name);
} BuiltinPragma;

static const BuiltinPragma BUILTIN_PRAGMAS[] = {
    {NULL, "once", pragma_once},
    {NULL, "pack", pragma_pack},
    {NULL, "omp", pragma_ignored},
    {NULL, "macro", pragma_removed},
    {NULL, "comptime", pragma_removed},
    {"GCC", "diagnostic", pragma_diagnostic},
    {"GCC", "visibility", pragma_visibility},
    {"STDC", "FP_CONTRACT", pragma_stdc},
    {"STDC", "FENV_ACCESS", pragma_stdc},
    {"STDC", "CX_LIMITED_RANGE", pragma_stdc},
    {"GCC", "unroll", pragma_loop_hint},
    {"clang", "loop", pragma_loop_hint},
    {"clang", "assume_nonnull", pragma_ignored},
    {NULL, "unroll", pragma_loop_hint},
    {NULL, "nounroll", pragma_loop_hint},
    {"GCC", "optimize", pragma_gcc_options},
    {"GCC", "target", pragma_gcc_options},
    {"GCC", "push_options", pragma_gcc_options},
    {"GCC", "pop_options", pragma_gcc_options},
    {"GCC", "reset_options", pragma_gcc_options},
    {"clang", "diagnostic", pragma_diagnostic},
    {"clang", "attribute", pragma_clang_attribute},
    {"cccc", "comptime", pragma_comptime},
    {"cccc", "emit", pragma_emit},
    {"cccc", "shared", pragma_shared},
    {"cccc", "end", pragma_end},
    {"cccc", "suite", pragma_suite},
    {"cccc", "link", pragma_link},
    {"cccc", "config", pragma_config},
    {"cccc", "reader", pragma_reader},
    {"cccc", "diagnostic", pragma_diagnostic},
};

// The row for the pragma starting at `tok`, with its name token in *name.
static const BuiltinPragma *find_builtin_pragma(Token *tok, Token **name) {
    for (size_t i = 0;
         i < sizeof(BUILTIN_PRAGMAS) / sizeof(*BUILTIN_PRAGMAS); i++) {
        const BuiltinPragma *p = &BUILTIN_PRAGMAS[i];
        if (p->ns && !equal(tok, p->ns))
            continue;
        Token *at = p->ns ? tok->next : tok;
        if (equal(at, p->name)) {
            *name = at;
            return p;
        }
    }
    return NULL;
}

static bool is_builtin_cccc_pragma(const char *name) {
    for (size_t i = 0;
         i < sizeof(BUILTIN_PRAGMAS) / sizeof(*BUILTIN_PRAGMAS); i++) {
        const BuiltinPragma *p = &BUILTIN_PRAGMAS[i];
        if (p->ns && !strcmp(p->ns, "cccc") && !strcmp(p->name, name))
            return true;
    }
    return false;
}

// The handler of the pragma starting at `tok`, in the input being read.
static SyntaxReg *find_pragma_handler(VirtualMachine *vm, Token *tok) {
    if (tok->next->at_bol || tok->next->kind == TK_EOF)
        return NULL;
    for (SyntaxReg *r = vm->compiler.pragma_regs; r; r = r->next)
        if (cc_syntax_reg_applies(r, vm->compiler.comptime.cur_input) &&
            equal(tok, r->ns) && equal(tok->next, r->pragma))
            return r;
    return NULL;
}

// Replaces a use of `reg` with a marker for the expansion pass. `op` is the
// `_Pragma` that spells it, NULL for a directive.
static Token *mark_pragma_use(VirtualMachine *vm, Token *tok, Token *op,
                              SyntaxReg *reg, Token **out) {
    if (vm->compiler.comptime.in_macro_mode) // handlers run in runtime code only
        return pragma_ignored(vm, tok, tok);
    PragmaUse *use  = arena_alloc(&vm->compiler.parser_arena, sizeof(*use));
    Token     *args = tok->next->next;
    *use            = (PragmaUse){.reg = reg, .edge = PRAGMA_LINE};
    if (reg->block) {
        bool begin = !args->at_bol && equal(args, "begin");
        if (!begin && (args->at_bol || !equal(args, "end")))
            error_tok(vm, args->at_bol ? tok : args,
                      "expected 'begin' or 'end' after '#pragma %s'",
                      reg->name);
        if (op)
            error_tok(vm, op, "'#pragma %s' is a block and needs the "
                              "directive form",
                      reg->name);
        use->edge = begin ? PRAGMA_BEGIN : PRAGMA_END;
        args      = args->next;
        if (!begin && !args->at_bol && args->kind != TK_EOF)
            error_tok(vm, args, "extra token after '#pragma %s end'",
                      reg->name);
    }
    char  *text = copy_raw_directive_line(vm, tok);
    Token *rest;
    use->args = copy_line(vm, &rest, args);
    cc_finish_pp_tokens(vm, use->args);

    Token *marker      = copy_token(vm, op ? op : tok);
    marker->kind       = TK_PRAGMA;
    marker->at_bol     = true;
    marker->has_space  = false;
    marker->line_delta = marker->file->line_delta;
    marker->filename   = marker->file->display_name;
    cc_stamp_token_state(vm, marker);
    tok_lit_mut(vm, marker)->str    = text;
    tok_lit_mut(vm, marker)->pragma = use;
    *out = (*out)->next = marker;
    return rest;
}

// A pragma that nothing handles.
static Token *unknown_pragma(VirtualMachine *vm, Token *tok) {
    if (equal(tok, "cccc"))
        error_tok(vm,
                  tok->next && tok->next->kind != TK_EOF ? tok->next : tok,
                  "unknown #pragma cccc directive");
    // Real SDK headers carry pragmas that only inform their own compiler.
    if (tok->file && tok->file->is_system_header)
        return pragma_ignored(vm, tok, tok);
    for (SyntaxReg *r = vm->compiler.pragma_regs; r; r = r->next)
        if (cc_syntax_reg_applies(r, vm->compiler.comptime.cur_input) &&
            equal(tok, r->ns))
            error_tok(vm, tok,
                      "no handler for this pragma is defined at this point, "
                      "and namespace '%s' has handlers",
                      r->ns);
    for (SyntaxReg *r = vm->compiler.pragma_regs; r; r = r->next)
        if (r->input >= 0 && vm->compiler.comptime.cur_input >= 0 &&
            equal(tok, r->ns))
            error_elsewhere(vm, tok, r->ns);
    if (vm->compiler.pp_records_syntax) {
        PragmaMiss *miss =
            arena_alloc(&vm->compiler.parser_arena, sizeof(*miss));
        *miss = (PragmaMiss){copy_token(vm, tok), vm->compiler.comptime.cur_input,
                             vm->compiler.pragma_misses};
        vm->compiler.pragma_misses = miss;
    }
    warn_tok(vm, tok, CCCC_WARN_CPP, "unknown pragma ignored");
    return pragma_ignored(vm, tok, tok);
}

// `op` is a `_Pragma` spelling the pragma `p`. A block is read line by line,
// which an operator in the middle of one does not fit.
static void refuse_block_operator(VirtualMachine *vm, Token *name,
                                  const BuiltinPragma *p, Token *op) {
    if (p->handle == pragma_reader)
        error_tok(vm, op, "'#pragma cccc reader' needs the directive form");
    if (p->handle != pragma_comptime && p->handle != pragma_emit &&
        p->handle != pragma_shared && p->handle != pragma_suite &&
        p->handle != pragma_end)
        return;
    if (!one_line_include(name))
        error_tok(vm, op,
                  "'#pragma cccc %.*s' is a block and needs the directive form",
                  name->len, name->loc);
}

static Token *handle_pragma_body(VirtualMachine *vm, Token *tok, Token *op,
                                 Token **out) {
    Token               *name    = NULL;
    const BuiltinPragma *builtin = find_builtin_pragma(tok, &name);
    if (builtin) {
        if (op)
            refuse_block_operator(vm, name, builtin, op);
        return builtin->handle(vm, tok, name);
    }
    SyntaxReg *reg = find_pragma_handler(vm, tok);
    if (reg)
        return mark_pragma_use(vm, tok, op, reg, out);
    return unknown_pragma(vm, tok);
}

static void queue_comptime_include(VirtualMachine *vm, const char *filename,
                                   bool is_dquote, const File *from) {
    char *line = arena_format(
        vm, is_dquote ? "#include \"%s\"" : "#include <%s>", filename);
    queue_comptime_entry(vm, CC_QUEUED_TEXT, line, from);
}

// Resolve a quoted relative include (e.g. "local.h") against the including
// file's directory (and the include search paths) before it gets replayed
// under the synthetic <comptime-include> filename during the comptime pass
// (expand_comptime_program in src/cccc/macros.c) — that synthetic file has no
// real directory of its own, so an unresolved relative path can't be found
// from there. Returns NULL (caller falls back to the raw filename) for URLs
// or names that don't resolve to an existing path.
static char *resolve_comptime_include_path(VirtualMachine *vm, Token *start_tok,
                                           char *filename, int filename_len,
                                           bool is_dquote) {
    if (include_claimed(vm, filename))
        return NULL;
    char *resolved = NULL;
    if (filename[0] != '/' && is_dquote) {
        char *rel = format_relative_path(vm, start_tok->file->name, filename);
        if (file_exists(rel))
            resolved = rel;
        // same embedded-header gap as the other two resolution
        // sites -- a quoted include written inside an embedded header
        // never matches the on-disk relative branch above. Returning the
        // normalized short name here (not the "<embedded>/..." key) is
        // enough: queue_comptime_include below requeues it as a fresh
        // `#include <name>` line, which the ordinary PP_INCLUDE handling
        // already resolves through try_embedded_std_header().
        if (!resolved) {
            char *embedded = resolve_embedded_relative_header(
                vm, start_tok->file ? start_tok->file->name : NULL, filename);
            if (embedded)
                resolved = embedded;
        }
    }
    if (!resolved)
        resolved = search_include_paths(vm, filename, filename_len, !is_dquote);
    if (!resolved && is_dquote)
        resolved = search_include_paths(vm, filename, filename_len, true);
    return resolved;
}

// The pragma spelled by the string of the `_Pragma` at `op`. Its text has no
// line of its own.
static Token *pragma_operator_text(VirtualMachine *vm, Token *op, Token *str) {
    char  *content = arena_format(vm, "%s\n", tok_lit(str)->str);
    Token *toks    = tokenize(
        vm, new_file(vm, str->file->name, str->file->file_no, content));
    for (Token *t = toks; t; t = t->next)
        tok_rare_mut(vm, t)->src_site = op;
    return toks;
}

// The file a token was written in, for one made from an `@name` too.
static File *written_in(Token *tok) {
    while (tok_rare(tok)->src_site)
        tok = tok_rare(tok)->src_site;
    return tok->file;
}

// An emit block being read: its lines are recorded as written.
typedef struct {
    bool        open;
    EmitEvent  *before; // the last event ahead of the block
    int         cond_depth;
    StringArray guarded; // the open conditional group, for a native build
    EmitRange  *range;
} EmitBlock;

static bool line_is_include(const char *line) {
    return !strncmp(line, "#include", 8) &&
           (line[8] == ' ' || line[8] == '<' || line[8] == '"');
}

// Keeps a directive for a native build. Nothing has evaluated the block's
// conditionals, so a group is kept whole, as one entry the host evaluates. A
// group that does not end in its block is taken apart instead: replayed, it
// would swallow the directives of ordinary code up to its #endif.
static void emit_block_directive(VirtualMachine *vm, EmitBlock *b,
                                 PPDir kind, char *line) {
    bool opens = kind == PP_IF || kind == PP_IFDEF || kind == PP_IFNDEF;
    if (!opens && !b->cond_depth) {
        push_emit_directive(vm, line, kind == PP_INCLUDE);
        return;
    }
    strarray_push(&b->guarded, line);
    b->cond_depth += opens ? 1 : kind == PP_ENDIF ? -1 : 0;
    if (b->cond_depth)
        return;
    size_t len = 0;
    for (int i = 0; i < b->guarded.len; i++)
        len += strlen(b->guarded.data[i]) + 1;
    char *group = arena_alloc(&vm->compiler.parser_arena, len), *q = group;
    for (int i = 0; i < b->guarded.len; i++) {
        size_t n = strlen(b->guarded.data[i]);
        memcpy(q, b->guarded.data[i], n);
        q[n] = '\n';
        q += n + 1;
    }
    q[-1] = '\0';
    push_emit_directive(vm, group, false);
    b->guarded.len = 0;
}

static void emit_block_line(VirtualMachine *vm, EmitBlock *b, Token *start,
                            bool in_body) {
    EmitEvent *before = vm->compiler.emit_events_tail;
    if (!b->open) {
        b->open          = true;
        b->before        = before;
        b->range         = arena_alloc(&vm->compiler.parser_arena,
                                       sizeof *b->range);
        *b->range        = (EmitRange){.next  = vm->compiler.emit_ranges,
                                       .file  = start->file->name,
                                       .first = start->line_no};
        vm->compiler.emit_ranges = b->range;
    }
    b->range->last = start->line_no;
    cc_record_emit_source(vm, copy_raw_directive_line(vm, start));
    EmitEvent *ev = vm->compiler.emit_events_tail;
    if (ev == before)
        return;
    ev->in_body = in_body;
    ev->file    = start->file->name;
    ev->range   = b->range;
    ev->guarded = guarded_by_cccc(vm, start->file);
}

// The block ended after `cur`. One that ends inside a body or an unfinished
// declaration has no file-scope calls to be ordered with.
static Token *emit_block_end(VirtualMachine *vm, EmitBlock *b, Token *cur,
                             Token *tmpl, bool between_decls) {
    b->open = false;
    for (int i = 0; i < b->guarded.len; i++)
        push_emit_directive(vm, b->guarded.data[i],
                            line_is_include(b->guarded.data[i]));
    free(b->guarded.data);
    b->guarded       = (StringArray){0};
    b->cond_depth    = 0;
    EmitEvent *first = b->before ? b->before->next
                                 : vm->compiler.emit_events_head;
    if (!first || !between_decls)
        return cur;
    cc_mark_emit_block(vm, first);
    return append_emit_marker(vm, cur, tmpl);
}

// Whether the output that ends at `cur` leaves no declaration open.
static bool at_decl_start(Token *cur, Token *head) {
    return cur == head || equal(cur, ";") || equal(cur, "}");
}

// Visit all tokens in `tok` while evaluating preprocessing
// macros and directives.
static Token *preprocess2(VirtualMachine *vm, Token *tok) {
    Token  head = {};
    Token *cur  = &head;
    // brace depth over every ordinary (non-directive) token this
    // function streams to the output, kept as a plain local -- an #include's
    // tokens are spliced directly into `tok`'s stream rather than reached by
    // a recursive call, so depth naturally carries across a file boundary
    // exactly like it should (an #include written inside a function body is
    // still inside that function once its own tokens are flattened in).
    // Consulted by the auto-capture gate below: an #include whose own
    // directive line is seen at depth > 0 is inside a function body and
    // must not be hoisted to file scope on replay -- see
    // track_brace_depth()'s comment.
    int       brace_depth = 0;
    EmitBlock block       = {0};

    while (tok->kind != TK_EOF) {
        if (block.open && !(ctx_top(vm) && ctx_top(vm)->type == CTX_EMIT))
            cur = emit_block_end(vm, &block, cur, tok,
                                 brace_depth == 0 && at_decl_start(cur, &head));
        if (tok->kind == TK_MACRO_SCOPE_PUSH) {
            macro_scope_push(vm, hashmap_snapshot(&vm->compiler.macros));
            tok = tok->next;
            continue;
        }
        if (tok->kind == TK_MACRO_SCOPE_POP) {
            hashmap_restore(&vm->compiler.macros, macro_scope_pop(vm));
            tok = tok->next;
            continue;
        }

        if (ctx_top(vm) && ctx_top(vm)->type == CTX_EMIT) {
            Token *start = tok;
            if (is_hash(start)) {
                if (is_pragma_cccc(start)) {
                    tok = handle_pragma_body(vm, tok->next->next, NULL, &cur);
                    continue;
                }
                // A `#pragma omp` inside a function body is a statement,
                // not a file-scope directive: it is dropped as in ordinary
                // source. The raw line is still recorded so serialized output
                // keeps it.
                if (brace_depth > 0 && is_pragma_omp(start)) {
                    emit_block_line(vm, &block, start, brace_depth > 0);
                    Token *after = start->next->next;
                    while (after->kind != TK_EOF && !after->at_bol)
                        after = after->next;
                    tok          = handle_pragma_body(vm, start->next->next,
                                                      NULL, &cur);
                    while (tok != after) {
                        tok->line_delta    = tok->file->line_delta;
                        tok->filename      = tok->file->display_name;
                        cc_stamp_token_state(vm, tok);
                        cur = cur->next = tok;
                        tok             = tok->next;
                    }
                    continue;
                }
                reject_url_in_emit(vm, start);
                emit_block_line(vm, &block, start, brace_depth > 0);
                // One in a body has no place at the top of a native build.
                if (brace_depth == 0)
                    emit_block_directive(vm, &block, pp_directive(start->next),
                                         copy_raw_directive_line(vm, start));
                tok = skip_line(vm, tok->next);
                continue;
            }
            // The line's head is rewritten first so the scan below sees
            // [[cccc::test]] for the `__test` keyword spelling too.
            while (try_rewrite_at_attr(vm, &tok) ||
                   try_rewrite_cccc_keyword_attr(vm, &tok)) {
            }
            // Scan for [[cccc::test]]/[[cccc::build]] in
            // emitted tokens so comptime emit blocks can generate
            // mode-attributed functions. Use a local pointer so the emit loop's
            // tok is unaffected.
            {
                Token *scan = tok;
                try_extract_attr_macro(vm, &scan, /*emit_scan=*/true);
            }
            note_conditional_code(vm, start->file);
            emit_block_line(vm, &block, start, brace_depth > 0);
            bool first_token = true;
            while (tok->kind != TK_EOF && (first_token || !tok->at_bol)) {
                if (try_rewrite_at_attr(vm, &tok) ||
                    try_rewrite_cccc_keyword_attr(vm, &tok))
                    continue;
                mark_cccc_spelled_attrs(vm, tok);
                // The host compiler gets the text, but not cccc's own blocks.
                if (equal(tok, "_Pragma") && equal(tok->next, "(") &&
                    tok->next->next->kind == TK_STR) {
                    Token *body = pragma_operator_text(vm, tok, tok->next->next);
                    Token *name = NULL;
                    const BuiltinPragma *p = find_builtin_pragma(body, &name);
                    if (p)
                        refuse_block_operator(vm, name, p, tok);
                }
                first_token        = false;
                tok->line_delta    = tok->file->line_delta;
                tok->filename      = tok->file->display_name;
                cc_stamp_token_state(vm, tok);
                track_brace_depth(&brace_depth, tok);
                cur = cur->next = tok;
                tok             = tok->next;
            }
            continue;
        }

        // while evaluating a #if/#elif constant expression
        // (pp_const_expr_depth > 0), don't macro-expand the operand of a
        // `defined`/`__has_*` operator that only exists here because an
        // outer macro expanded *to* it (e.g. Apple SDK headers wrapping
        // `defined(__DRIVERKIT_VERSION_MIN_REQUIRED)` inside their own
        // compat macros). A literal top-level occurrence of these operators
        // is already handled by read_const_expr() before this function ever
        // runs; this guard exists only for the operators a macro expansion
        // reveals mid-stream. Pass the operator and its raw operand straight
        // through so eval_const_expr()'s post-expansion rewrite pass
        // (rewrite_pp_operators()) can turn them into 0/1 correctly -- same
        // as it would for a literal, pre-expansion `defined(FOO)`.
        if (vm->compiler.pp_const_expr_depth > 0) {
            // "defined" is listed although it is not a macro; every __has_*
            // operator is also registered as an operator macro, which this
            // guard keeps from expanding inside #if.
            static char *const pp_operand_protect[] = {
                "defined",
                "__has_include",
                "__has_feature",
                "__has_extension",
                "__has_attribute",
                "__has_builtin",
                "__has_c_attribute",
                "__has_cpp_attribute",
                "__has_embed",
                "__has_declspec_attribute",
                "__has_warning",
                "__has_include_next",
                NULL};
            char *matched = NULL;
            for (int i = 0; pp_operand_protect[i]; i++) {
                if (equal(tok, pp_operand_protect[i])) {
                    matched = pp_operand_protect[i];
                    break;
                }
            }
            // An operator-shaped identifier not in the list above (an
            // operator CCCC has never heard of) gets the same protection
            // generically, by prefix, so rewrite_pp_operators()'s
            // unknown-operator fallback arm sees it intact on the final
            // pass instead of a general macro lookup mangling it first.
            if (!matched && tok->kind == TK_IDENT && tok->len > 6 &&
                memcmp(tok->loc, "__has_", 6) == 0)
                matched = "__has_unknown";
            if (matched) {
                cur = cur->next = copy_token(vm, tok);
                tok             = tok->next;
                if (tok->kind != TK_EOF && equal(tok, "(")) {
                    int paren_depth = 0;
                    do {
                        if (equal(tok, "("))
                            paren_depth++;
                        else if (equal(tok, ")"))
                            paren_depth--;
                        cur = cur->next = copy_token(vm, tok);
                        tok             = tok->next;
                    } while (paren_depth > 0 && tok->kind != TK_EOF);
                } else if (!strcmp(matched, "defined") &&
                           tok->kind == TK_IDENT) {
                    // "defined FOO" (no parens) form.
                    cur = cur->next = copy_token(vm, tok);
                    tok             = tok->next;
                }
                continue;
            }
        }

        // Inside a comptime block the text goes to the comptime pass, never the
        // runtime unit. Handled before macro expansion so the text is captured
        // as written. Skipped while a #if expression is evaluated (its tokens
        // belong to a synthetic file).
        if (!vm->compiler.pp_const_expr_depth) {
            ComptimeCtxEntry *cb = ctx_top(vm);
            if (cb && cb->type == CTX_COMPTIME) {
                if (written_in(tok) != cb->file) {
                    if (cb->needs_end)
                        warn_tok(vm, tok, CCCC_WARN_COMPTIME_BLOCK_LEAK,
                                 "unclosed #pragma cccc comptime begin in "
                                 "included file; "
                                 "block closed automatically");
                    ctx_pop(vm);
                } else if (!is_hash(tok)) {
                    if (cb->header_block) {
                        tok = tok->next;
                        continue;
                    }
                    vm->compiler.pp_out_first = head.next;
                    vm->compiler.pp_out_last  = cur == &head ? NULL : cur;
                    if (try_rewrite_at_attr(vm, &tok) ||
                        try_rewrite_cccc_keyword_attr(vm, &tok))
                        continue;
                    if (try_extract_attr_macro(vm, &tok, false))
                        continue;
                    Token *call_end = NULL;
                    if (capture_block_token(vm, &tok, &call_end))
                        continue;
                    while (call_end && tok != call_end) {
                        tok->line_delta = tok->file->line_delta;
                        tok->filename   = tok->file->display_name;
                        cc_stamp_token_state(vm, tok);
                        track_brace_depth(&brace_depth, tok);
                        cur = cur->next = tok;
                        tok             = tok->next;
                    }
                    if (call_end)
                        continue;
                }
            }
        }

        if (vm->compiler.cond_incl && vm->compiler.cond_incl->within_cccc &&
            !is_hash(tok))
            note_conditional_code(vm, cc_token_used_in(tok));

        // If it is a macro, expand it.
        if (expand_macro(vm, &tok, tok))
            continue;

        // Pass through if it is not a "#".
        if (!is_hash(tok)) {
            // Intercept [[cccc::macro]] / __attribute__((macro)) and comptime
            // attribute blocks before they reach the parser. On a match,
            // the definition is extracted into the MacroFn/ComptimeVar list
            // and tok is advanced past it; nothing is added to the output.
            // `@name` and `__comptime`-style keywords are rewritten to the
            // canonical attribute form so that try_extract_attr_macro sees
            // [[cccc::name(...)]] as usual.
            if (try_rewrite_at_attr(vm, &tok) ||
                try_rewrite_cccc_keyword_attr(vm, &tok))
                continue;
            vm->compiler.pp_out_first = head.next;
            vm->compiler.pp_out_last  = cur == &head ? NULL : cur;
            if (try_extract_attr_macro(vm, &tok, false))
                continue;

            mark_cccc_spelled_attrs(vm, tok);

            // _Pragma("string") — C99 §6.10.9: equivalent to #pragma string
            if (equal(tok, "_Pragma")) {
                Token *op = tok;
                tok       = tok->next;
                tok = skip(vm, tok, "(");
                if (tok->kind != TK_STR)
                    error_tok(vm, tok, "_Pragma requires a string literal");
                Token *pragma_toks = pragma_operator_text(vm, op, tok);
                tok = tok->next;
                tok = skip(vm, tok, ")");
                vm->compiler.pp_brace_depth = brace_depth;
                if (pragma_toks->kind != TK_EOF)
                    handle_pragma_body(vm, pragma_toks, op, &cur);
                continue;
            }

            // Extension: inline #embed — '#' not at beginning of line
            if (equal(tok, "#") && equal(tok->next, "embed")) {
                if (vm->compiler.c_std < CCCC_STD_C23)
                    error_tok(vm, tok, "'#embed' is not available before C23");
                tok = handle_embed_directive(vm, tok->next->next, tok, true);
                continue;
            }

            tok->line_delta = tok->file->line_delta;
            tok->filename   = tok->file->display_name;
            // Stamp the diagnostic state warn_tok uses and the #pragma pack
            // cap struct_union_decl reads.
            cc_stamp_token_state(vm, tok);
            track_brace_depth(&brace_depth, tok);
            cur = cur->next = tok;
            tok             = tok->next;
            continue;
        }

        Token *start = tok;
        tok          = tok->next;

        if (tok->kind == TK_PP_NUM) {
            read_line_marker(vm, &tok, tok);
            continue;
        }

        // Directives inside a comptime or shared block are never valid to a
        // downstream system compiler, so their file can't be re-emitted as a
        // raw #include for a native build (see cc_native_build's re-emission
        // filter).
        ComptimeCtxEntry *dir_ctx = ctx_top(vm);
        // A one-line include is an `#include` in a block that holds only it.
        ComptimeCtxEntry one_line_ctx;
        bool             one_line = false;
        if (equal(tok, "pragma") && equal(tok->next, "cccc") &&
            (equal(tok->next->next, "comptime") ||
             equal(tok->next->next, "shared"))) {
            Token *name    = tok->next->next;
            Token *include = one_line_include(name);
            if (include) {
                bool shared = equal(name, "shared");
                if (dir_ctx && (shared || dir_ctx->type == CTX_COMPTIME))
                    error_tok(vm, start,
                              "#pragma cccc %.*s: blocks cannot be nested",
                              name->len, name->loc);
                one_line_ctx = (ComptimeCtxEntry){
                    .type = shared ? CTX_SHARED : CTX_COMPTIME,
                    .file = start->file,
                };
                dir_ctx  = &one_line_ctx;
                one_line = true;
                tok      = start->next = include;
            }
        }
        bool              in_shared = dir_ctx && dir_ctx->type == CTX_SHARED &&
                                      start->file == dir_ctx->file;
        if (start->file &&
            (in_shared || (dir_ctx && dir_ctx->type == CTX_COMPTIME &&
                           pp_directive(tok) == PP_INCLUDE)))
            cc_mark_cccc_only_file(vm, start->file->name);

        // Auto-capture: when not using --emit-only, record directives from any
        // command-line input file (not just input_files[0]) that are outside
        // comptime blocks verbatim, so they appear in --lowered output
        // without needing [[cccc::emit]] annotations, and get replayed into
        // a native build/-m output for the host compiler.
        // Skip during the macro-compilation preprocessing pass (in_macro_mode)
        // since those token streams re-use primary_file pointers but are not
        // part of the user-visible source.
        // was `vm->compiler.primary_file && start->file ==
        // vm->compiler.primary_file` -- primary_file only ever names
        // input_files[0] (cc_preprocess/linker.c pin it to the *first* input
        // file forever), so a non-primary translation unit's own #includes
        // (e.g. <stdlib.h>, <stdio.h>) were never captured, and so never
        // replayed -- the host compiler then rejected size_t/malloc/free/
        // puts as undeclared even though tu2.c alone compiled fine. Widened
        // to cc_file_is_command_line_input() (preprocess.c), the same test
        // already established for
        // serialize_program.c's/parse_types.c's own primary_file-keyed drops.
        // One residual: directives from more than one TU can now collide in the
        // replayed output (e.g. two TUs each #define-ing the same macro to
        // different values) -- harmless, since by the time this text is
        // replayed every TU has already been fully parsed into AST using its
        // own, now-per-TU macro state; the replayed text exists only to
        // bring types/library declarations into scope for the host compiler, so
        // a colliding #define is at worst a host redefinition warning, not a
        // semantic change. See docs/headers.md.
        char *ac_include_line = NULL; // set below when this directive
                                      // is a captured #include that got
                                      // auto-captured, so the PP_INCLUDE
                                      // case can pair it with its resolved
                                      // path once that's known
        // set below when this directive is a PP_INCLUDE whose
        // *includer* (start->file) is itself already a captured,
        // non-bundled, non-cccc-only file -- so whatever this directive
        // resolves to, if it turns out to be one of CCCC's own bundled
        // headers, is reached by the host compiler through the includer's
        // own replayed #include and should be marked captured too (see the
        // mark_cccc_bundled_file() call sites in the PP_INCLUDE case
        // below). Deliberately mutually exclusive with ac_include_line
        // above in practice -- a directive that qualifies for direct
        // auto-capture has its own target registered directly by that path
        // instead.
        PendingDirective *ac_pending = NULL;
        {
            ComptimeCtxEntry *_ac = dir_ctx;
            // under --lowered, an unrouted directive from a
            // *non-primary* command-line input is not replayed. Additional
            // inputs there are comptime-support modules (their bodies are
            // forwarded into the comptime program by, on demand)
            // none of their runtime code reaches the serialized output, so
            // their own #include/#define scaffolding has no business in it
            // either, and a downstream `cc` should not need the extra -I to
            // resolve a leaked quoted include. a native build/-m are unaffected
            // (the whole program is emitted there, so widening still
            // applies); a shared block still opts a directive in
            // from any file.
            bool _ac_generated_nonprimary =
                vm->compiler.emit_generated_only && !in_shared && start->file &&
                start->file != vm->compiler.primary_file &&
                cc_file_is_command_line_input(vm, start->file->name) &&
                !cc_file_is_cccc_only(vm, start->file->name);
            // (found closing own pthread.h work): a
            // cccc-only header's (is_cccc_supplied_only_header --
            // stdbit.h/uchar.h/threads.h)
            // #include line is deliberately suppressed by serialize_program.c's
            // replay loop (cc_file_is_cccc_only), and its own type/function
            // definitions are re-derived to compensate -- but a
            // *plain, non-cccc-only* header that IT #includes (threads.h's
            // own `#include "pthread.h"`/`"time.h"`) was neither replayed
            // (this gate only fired for a command-line input file) nor
            // re-derived (re-derivation only covers types the parser itself
            // saw declarations for, not a header pulled in transitively) --
            // so a real host compiler reprocessing the re-derived text hit
            // "unknown type name 'pthread_key_t'"/"'struct timespec' will
            // not be visible", types nothing declared. mark_cccc_only_file
            // for the outer header runs before its own body is walked (see
            // the PP_INCLUDE case below), so cc_file_is_cccc_only(start->
            // file->name) is already true here for a directive nested
            // inside one -- widen the gate to also auto-capture from a
            // cccc-only includer, not just a command-line input file.
            // an #include written inside a function body (brace_
            // depth > 0) is not replayable at file scope -- its own tokens
            // are already parsed and serialized in place inside whatever
            // function encloses it, so hoisting the directive line too
            // just duplicates it, and the duplicate copy's contents don't
            // even parse standalone at file scope (they typically aren't a
            // legal top-level declaration at all). Scoped to PP_INCLUDE
            // only: a #define/#undef written inside a function body has no
            // block scope in C, so hoisting one is harmless and this gate
            // must not widen to suppress it.
            bool _ac_in_function_include =
                brace_depth > 0 && pp_directive(tok) == PP_INCLUDE;
            if (!vm->compiler.comptime.in_macro_mode && !_ac_generated_nonprimary &&
                !_ac_in_function_include &&
                // a #warning was already reported (or silenced) here
                pp_directive(tok) != PP_WARNING && start->file &&
                (cc_file_is_command_line_input(vm, start->file->name) ||
                 !strcmp(start->file->name, CCCC_PRELUDE_FILE) ||
                 cc_file_is_cccc_only(vm, start->file->name) ||
                 // What the runtime part of a library header includes.
                 (pp_directive(tok) == PP_INCLUDE &&
                  cc_name_is_library_header(start->file->name))) &&
                !(_ac && _ac->type == CTX_COMPTIME) && !is_pragma_cccc(start) &&
                !is_pragma_pack(start) && !is_pragma_visibility(start) &&
                !is_pragma_gcc_options(start) && !is_pragma_positional(start) &&
                !is_pragma_omp(start) &&
                !(pp_directive(tok) == PP_PRAGMA &&
                  find_pragma_handler(vm, tok->next))) {
                char *_ac_line =
                    copy_raw_directive_line(vm, one_line ? tok : start);
                if (one_line) {
                    _ac_line = arena_format(vm, "#%s", _ac_line);
                    normalize_include_operand_spacing(_ac_line);
                }
                // cccc's own headers name the host's by these spellings.
                if (pp_directive(tok) == PP_INCLUDE &&
                    !cc_file_is_command_line_input(vm, start->file->name) &&
                    !cc_file_is_cccc_bundled(vm, start->file->name))
                    _ac_line = replayed_include_line(vm, start->file->name,
                                                     _ac_line);
                push_emit_directive(vm, _ac_line,
                                    pp_directive(tok) == PP_INCLUDE);
                // A cccc-only header's own guard and #defines mean nothing to
                // the host; only its #includes are replayed there.
                if (!(vm->compiler.emit_generated_only &&
                      !cc_file_is_command_line_input(vm, start->file->name) &&
                      pp_directive(tok) != PP_INCLUDE) &&
                    !settles_conditional(vm, tok))
                    cc_record_emit_source(vm, _ac_line);
                if (pp_directive(tok) == PP_INCLUDE)
                    ac_include_line = _ac_line;
            } else if (!vm->compiler.comptime.in_macro_mode &&
                       !_ac_in_function_include &&
                       (pp_directive(tok) == PP_INCLUDE ||
                        pp_directive(tok) == PP_DEFINE ||
                        pp_directive(tok) == PP_UNDEF) &&
                       start->file &&
                       !(_ac && _ac->type == CTX_COMPTIME) &&
                       // the includer itself must not be one of
                       // CCCC's own bundled/cccc-only headers -- `#include
                       // <uchar.h>` replays to the *host's* uchar.h under
                       // a native build, whose own include graph is not CCCC's
                       // to vouch for (uchar.h -> "wchar.h" is the
                       // case) needs this exact exclusion to keep
                       // re-deriving/replaying as before). Mixed key convention
                       // deliberately: the two maps checked here have different
                       // canonicalization contracts
                       // (cccc_bundled_files/cccc_only_files are raw File.name
                       // strings; captured_include_targets is canonicalized),
                       // each honoring its own.
                       !cc_file_is_cccc_bundled(vm, start->file->name) &&
                       !cc_file_is_cccc_only(vm, start->file->name) &&
                       hashmap_get(
                           &vm->compiler.captured_include_targets,
                           cc_canonical_path_key(vm, start->file->name))) {
                char *line = copy_raw_directive_line(vm, one_line ? tok : start);
                if (one_line)
                    line = arena_format(vm, "#%s", line);
                bool is_include = pp_directive(tok) == PP_INCLUDE;
                if (is_include)
                    line = replayed_include_line(vm, start->file->name, line);
                PendingDirective *pending =
                    push_pending_directive(vm, start->file->name, line);
                if (is_include)
                    ac_pending = pending;
            }
        }

        if (dir_ctx && dir_ctx->type == CTX_COMPTIME && !dir_ctx->header_block &&
            !one_line && start->file == dir_ctx->file &&
            (pp_directive(tok) == PP_DEFINE || pp_directive(tok) == PP_UNDEF))
            queue_comptime_entry(vm, CC_QUEUED_TEXT,
                                 copy_raw_directive_line(vm, start),
                                 start->file);
        if (dir_ctx && dir_ctx->type == CTX_COMPTIME && dir_ctx->header_block &&
            start->file == dir_ctx->file) {
            switch (pp_directive(tok)) {
                case PP_INCLUDE:
                case PP_INCLUDE_NEXT:
                case PP_EMBED:
                case PP_DEFINE:
                case PP_UNDEF:
                case PP_LINE:
                case PP_ERROR:
                case PP_WARNING:
                    while (tok->kind != TK_EOF && !tok->at_bol)
                        tok = tok->next;
                    continue;
                default:
                    break;
            }
        }

        bool settled = settles_conditional(vm, tok);
        switch (pp_directive(tok)) {
            case PP_INCLUDE: {
                bool         is_dquote;
                int          filename_len;
                char        *filename = read_include_filename(
                    vm, &tok, tok->next, &is_dquote, &filename_len);
                // Comptime includes and ordinary includes inside a comptime
                // block are queued for the comptime pass only; they never reach
                // the runtime TU. Resolve the absolute path before queueing so
                // that quoted relative includes like #include "local.h"
                // in a comptime block can be found from the synthetic comptime
                // preprocessing context.
                if (dir_ctx && dir_ctx->type == CTX_COMPTIME) {
                    tok            = skip_line(vm, tok);
                    char *resolved = resolve_comptime_include_path(
                        vm, start, filename, filename_len, is_dquote);
                    // Unresolved (e.g. a URL, or a name genuinely not found
                    // anywhere) falls back to the original filename/quoting
                    // unchanged.
                    // The comptime pass reads it later: a change to it
                    // reloads this input.
                    if (resolved)
                        dep_record(vm, resolved);
                    queue_comptime_include(vm, resolved ? resolved : filename,
                                           resolved ? false : is_dquote, start->file);
                    break;
                }
                // Shared includes go to both contexts: queue for comptime, then
                // fall through to the normal runtime splice below. Resolve the
                // absolute path before queueing so that quoted relative
                // includes like #include "local.h" in a shared block can be
                // found from the synthetic comptime preprocessing context.
                if (in_shared) {
                    char *shared_path = resolve_comptime_include_path(
                        vm, start, filename, filename_len, is_dquote);
                    // Queue as an angle-bracket include so the absolute path is
                    // used directly (no relative-path ambiguity in comptime
                    // context).
                    queue_comptime_include(
                        vm, shared_path ? shared_path : filename, false, start->file);
                }
                // Gate standard headers that require a minimum C version.
                {
                    static const struct {
                        const char *name;
                        CStdVersion min;
                    } gates[] = {// C99 headers
                                 {"complex.h", CCCC_STD_C99},
                                 {"fenv.h", CCCC_STD_C99},
                                 {"inttypes.h", CCCC_STD_C99},
                                 {"iso646.h", CCCC_STD_C99},
                                 {"stdbool.h", CCCC_STD_C99},
                                 {"stdint.h", CCCC_STD_C99},
                                 {"tgmath.h", CCCC_STD_C99},
                                 {"wchar.h", CCCC_STD_C99},
                                 {"wctype.h", CCCC_STD_C99},
                                 // C11 headers
                                 {"stdalign.h", CCCC_STD_C11},
                                 {"stdatomic.h", CCCC_STD_C11},
                                 {"stdnoreturn.h", CCCC_STD_C11},
                                 {"uchar.h", CCCC_STD_C11},
                                 {NULL, 0}};
                    for (int gi = 0; gates[gi].name; gi++) {
                        if (strcmp(filename, gates[gi].name) == 0 &&
                            vm->compiler.c_std < gates[gi].min) {
                            const char *req =
                                gates[gi].min == CCCC_STD_C11 ? "C11" : "C99";
                            error_tok(vm, start->next,
                                      "<%s> is not available before %s",
                                      filename, req);
                            break;
                        }
                    }
                }
                tok = skip_line(vm, tok);
                bool cccc_header = cc_name_is_cccc_header(filename);
                // The host finds no <cccc/...>, so it cannot read a header
                // that includes one, unless it skips that line.
                bool host_skips =
                    cccc_header && guarded_by_cccc(vm, start->file);
                if (!cccc_header)
                    note_conditional_code(vm, start->file);
                else if (!host_skips && !vm->compiler.comptime.in_macro_mode &&
                         !cc_file_is_command_line_input(vm, start->file->name) &&
                         !cc_file_is_own_header(vm, start->file->name))
                    cc_mark_cccc_only_file(vm, start->file->name);

                // Claimed names (URLs, with both <...> and "...")
                if (include_claimed(vm, filename)) {
                    char  why[512];
                    char *cache_path =
                        include_resolve(vm, filename, why, sizeof why);
                    if (!cache_path)
                        error_tok(vm, start->next, "%s", why);
                    if (brace_depth == 0)
                        record_included_from(vm, start, cache_path);
                    // Track URL -> cache path mapping for error reporting
                    hashmap_put(&vm->compiler.url_to_path, cache_path,
                                (void *)filename);
                    // register the fetched cache path so the
                    // a native build/-m/--lowered replay loop
                    // (cc_serialize_program, serialize_program.c) can rewrite
                    // this directive to the on-disk cache entry instead of
                    // re-emitting the raw URL, which the host cc cannot
                    // resolve. Guarded on cache_path being non-NULL --
                    // error_tok() above accumulates rather than aborting, so
                    // a fetch failure must not register a NULL "resolved
                    // path" (indistinguishable from "never captured").
                    if (cache_path && ac_include_line) {
                        hashmap_put(&vm->compiler.emit_include_paths,
                                    ac_include_line, cache_path);
                        mark_include_target_captured(vm, cache_path);
                    }
                    tok = include_file(vm, tok, cache_path, start->next->next,
                                       filename, false);
                    continue;
                }

                if (filename[0] != '/' && is_dquote) {
                    char *path =
                        format_relative_path(vm, start->file->name, filename);
                    if (file_exists(path)) {
                        if (brace_depth == 0)
                            record_included_from(vm, start, path);
                        record_include_edge(
                            vm, start->file ? start->file->name : NULL,
                            path);
                        if (ac_include_line) {
                            hashmap_put(&vm->compiler.emit_include_paths,
                                        ac_include_line, path);
                            mark_include_target_captured(vm, path);
                        }
                        // a bundled header quote-#including another
                        // bundled header by relative path (uchar.h's own
                        // `#include "wchar.h"`) takes this early branch,
                        // not the general search_include_paths() branch
                        // further down that also marks bundled headers --
                        // without this, `mbrtowc()`'s Obj.tok would still
                        // point at wchar.h and gate below would
                        // still treat it as "supplied by the replayed
                        // #include" even though it isn't (real bug this
                        // ticket is about: `#include <uchar.h>` replays to
                        // the *host's* uchar.h, which never declares
                        // mbrtowc()). get_std_header() identifies the target
                        // by name, same test the on-disk branch below uses.
                        if (path_is_cccc_copy(filename, path) ||
                            cc_name_is_cccc_header(path))
                            mark_cccc_bundled_file(vm, path);
                        // the mark below used to sit inside the
                        // get_std_header branch above, so the
                        // transitive-capture closure only ever grew one
                        // bundled hop past a captured includer -- a
                        // *non-bundled* target reached this way (e.g. a
                        // user header's own `#include "cccc.h"`, itself
                        // reached through an already-captured header) was
                        // never added, so a CCCC bundled header *that*
                        // header goes on to #include (e.g. cccc.h's own
                        // `#include <string.h>`) never saw
                        // ac_pending set for its own directive
                        // and stayed uncaptured
                        // fallback-prototype pass then re-declared
                        // memcpy/memset/strlen/etc even though the
                        // replayed #include chain already supplies them
                        //. Marking every transitively-reached
                        // target here, bundled or not, lets the closure
                        // continue through an arbitrary run of ordinary
                        // headers before it reaches a bundled one; the
                        // ac_pending gate itself still requires
                        // *this* directive's own includer to be
                        // non-bundled/non-cccc-only, so a bundled ->
                        // bundled chain (uchar.h -> "wchar.h" is the
                        // case) still stops the closure exactly where it
                        // did before.
                        if (ac_pending)
                            mark_transitive_include_target(vm, path, ac_pending);
                        tok = include_file(vm, tok, path, start->next->next,
                                           filename,
                                           start->file->is_system_header);
                        break;
                    }
                }

                // a quoted include written INSIDE an embedded header
                // (e.g. an embedded header's own `#include "../stddef.h"`) --
                // the on-disk relative branch just above always misses (the
                // synthetic "<embedded>/..." base path never exists on
                // disk), so without this it degrades straight to
                // search_include_paths()/try_embedded_std_header() below,
                // both of which key on the include's own literal spelling --
                // "../stddef.h" can never be a table key. Resolve it against
                // the embedded header's own virtual directory instead.
                if (is_dquote) {
                    char *resolved = resolve_embedded_relative_header(
                        vm, start->file ? start->file->name : NULL, filename);
                    if (resolved) {
                        const char *embedded_src =
                            try_embedded_std_header(vm, resolved);
                        if (embedded_src) {
                            if (ac_include_line) {
                                hashmap_put(&vm->compiler.emit_include_paths,
                                            ac_include_line,
                                            embedded_header_key(vm, resolved));
                                mark_include_target_captured(
                                    vm, embedded_header_key(vm, resolved));
                            }
                            if (brace_depth == 0)
                                record_included_from(
                                    vm, start,
                                    embedded_header_key(vm, resolved));
                            if (is_cccc_supplied_only_header(resolved))
                                cc_mark_cccc_only_file(
                                    vm, embedded_header_key(vm, resolved));
                            mark_cccc_bundled_file(
                                vm, embedded_header_key(vm, resolved));
                            if (ac_pending)
                                mark_transitive_include_target(
                                    vm, embedded_header_key(vm, resolved),
                                    ac_pending);
                            tok = include_embedded_header(vm, tok, resolved,
                                                          embedded_src,
                                                          start->next->next);
                            break;
                        }
                    }
                }

                char *path = search_include_paths(vm, filename, filename_len,
                                                  !is_dquote);

                bool found_in_sys = false;
                if (!path && is_dquote) {
                    path =
                        search_include_paths(vm, filename, filename_len, true);
                    found_in_sys = (path != NULL);
                }

                if (!path) {
                    // Nothing on disk (no -I hit, no CCCC ./include fallback —
                    // e.g. cccc running from a CWD that isn't its own repo, or
                    // a copied binary with no include/ alongside it). Fall back
                    // to the header text embedded in the binary itself
                    // (src/core/std_table.c). This is what makes standard
                    // headers resolve with
                    // zero configuration regardless of process CWD
                    //.
                    const char *embedded_src = try_embedded_std_header(vm, filename);
                    if (embedded_src) {
                        // register this include's provenance BEFORE the
                        // splice below -- the same header may already have been
                        // seen once (e.g. in a comptime block earlier in this
                        // same TU), in which case include_embedded_header()
                        // early- returns on its #pragma once/include-guard
                        // check without reaching any registration of its own.
                        // The #include line is still replayed verbatim into
                        // --lowered output regardless (emit_directives,
                        // above), so path_is_captured() (serialize_type.c)
                        // needs to know this key is supplied by it -- otherwise
                        // serialize_type_defs_for_owner() re-derives the type's
                        // definition on top of the replayed #include, a
                        // redefinition the host compiler rejects.
                        //
                        // Deliberately NOT paired with a record_include_edge()
                        // call the way the two on-disk branches above are:
                        // under a native build/--lowered the downstream compiler
                        // opens the real system header, not CCCC's embedded
                        // copy, so a cc_file_is_cccc_only() closure computed
                        // over the embedded copy would answer a question about
                        // the wrong file -- it could only ever cause a false
                        // suppression of a legitimate #include.
                        if (ac_include_line) {
                            hashmap_put(&vm->compiler.emit_include_paths,
                                        ac_include_line,
                                        embedded_header_key(vm, filename));
                            mark_include_target_captured(
                                vm, embedded_header_key(vm, filename));
                        }
                        if (brace_depth == 0)
                            record_included_from(
                                vm, start, embedded_header_key(vm, filename));
                        // a header whose CCCC copy is the only
                        // implementation likely to exist on a typical host
                        // (see is_cccc_supplied_only_header's comment above)
                        // must never be replayed as a raw #include the host
                        // compiler can't resolve -- reuse
                        // cccc-only machinery wholesale by marking this exact
                        // key (the same one just registered above) cccc-only,
                        // so serialize_program.c's #include-replay loop
                        // suppresses it and this header's own content is
                        // re-derived instead of relied upon.
                        if (is_cccc_supplied_only_header(filename)) {
                            cc_mark_cccc_only_file(
                                vm, embedded_header_key(vm, filename));
                            // The includer cannot be replayed either: the
                            // host would open it and fail on this include.
                            record_include_edge(
                                vm, start->file ? start->file->name : NULL,
                                embedded_header_key(vm, filename));
                        }
                        // this whole branch is CCCC's own embedded
                        // header table (try_embedded_std_header, above) --
                        // unconditionally mark it bundled so a bodiless
                        // declaration sourced from it (e.g. bundled
                        // uchar.h's own `#include "wchar.h"` declaring
                        // mbrtowc()) isn't mistaken for "supplied by the
                        // user's own replayed #include" by
                        // prototype-suppression gate in serialize_program.c.
                        mark_cccc_bundled_file(
                            vm, embedded_header_key(vm, filename));
                        if (ac_pending)
                            mark_transitive_include_target(
                                vm, embedded_header_key(vm, filename),
                                ac_pending);
                        tok = include_embedded_header(
                            vm, tok, filename, embedded_src, start->next->next);
                        break;
                    }
                }

                if (brace_depth == 0)
                    record_included_from(vm, start, path ? path : filename);
                if (!host_skips)
                    record_include_edge(vm,
                                        start->file ? start->file->name : NULL,
                                        path ? path : filename);
                if (ac_include_line) {
                    hashmap_put(&vm->compiler.emit_include_paths,
                                ac_include_line, path ? path : filename);
                    mark_include_target_captured(
                        vm, path ? path : filename);
                }
                // same reasoning as the embedded branch above -- this is
                // the branch a polyfill header resolves through when found on
                // disk (e.g. under the test targets' -I./include), which
                // own investigation found is not merely the
                // embedded-table case the ticket described.
                if (is_cccc_supplied_only_header(filename) &&
                    path_is_cccc_copy(filename, path))
                    cc_mark_cccc_only_file(vm, path ? path : filename);
                // an on-disk hit (e.g. `-I./include`) for a name
                // CCCC also bundles (get_std_header() != NULL, independent
                // of wants_builtin_header()'s "prefer host" policy) is
                // CCCC's own copy, not a real host header -- mark it the
                // same way the embedded branch above does, so
                // prototype-suppression gate can tell the two apart
                // regardless of which of the two resolution paths a given
                // invocation took (this on-disk path is what the test
                // harness's standard -I./include invocation always uses).
                if (path_is_cccc_copy(filename, path) ||
                    cc_name_is_cccc_header(path))
                    mark_cccc_bundled_file(vm, path ? path : filename);
                // same widening as the quote-relative on-disk branch
                // above -- mark every transitively-reached target, not just
                // a bundled one, so the capture closure can pass through an
                // arbitrary run of ordinary (non-bundled) `-I`-resolved
                // headers before it reaches CCCC's own bundled copy of a
                // standard header. See that branch's own comment for the
                // full rationale.
                if (ac_pending)
                    mark_transitive_include_target(
                        vm, path ? path : filename, ac_pending);
                tok = include_file(vm, tok, path ? path : filename,
                                   start->next->next, filename,
                                   !is_dquote || found_in_sys ||
                                       (start->file &&
                                        start->file->is_system_header));
                break;
            }
            case PP_INCLUDE_NEXT: {
                bool  ignore;
                int   filename_len;
                char *filename = read_include_filename(vm, &tok, tok->next,
                                                       &ignore, &filename_len);
                tok            = skip_line(vm, tok);
                char *path     = search_include_next(
                    vm, filename,
                    start->file ? start->file->include_next_start : 0);
                // A host header's #include_next is aimed at the compiler's own
                // copy (glibc's limits.h); that role is CCCC's bundled header.
                const char *next_embedded =
                    path ? NULL : try_embedded_std_header(vm, filename);
                if (next_embedded) {
                    mark_cccc_bundled_file(vm,
                                           embedded_header_key(vm, filename));
                    tok = include_embedded_header(
                        vm, tok, filename, next_embedded, start->next->next);
                    break;
                }
                record_include_edge(vm, start->file ? start->file->name : NULL,
                                    path ? path : filename);
                tok = include_file(vm, tok, path ? path : filename,
                                   start->next->next, filename, !ignore);
                break;
            }
            case PP_DEFINE:
                read_macro_definition(vm, &tok, tok->next);
                cc_token_release(vm, start, start->next);
                break;
            case PP_UNDEF:
                tok = tok->next;
                if (tok->kind != TK_IDENT)
                    error_tok(vm, tok, "macro name must be an identifier");
                undef_macro(vm, arena_strndup(vm, tok->loc, tok->len));
                queue_file_undef(vm, tok);
                tok = skip_line(vm, tok->next);
                break;
            case PP_IF: {
                bool by_cccc = cccc_decides(vm, tok);
                long val     = eval_const_expr(vm, &tok, tok);
                CondIncl *ci = push_cond_incl(vm, start->next, val);
                note_cccc_decides(ci, by_cccc);
                ci->settled  = settled;
                if (!val)
                    tok = skip_cond_incl(vm, start, tok);
                break;
            }
            case PP_IFDEF: {
                Macro *ifdef_m = find_macro(vm, tok->next);
                if (ifdef_m)
                    ifdef_m->use_count++;
                CondIncl *ci = push_cond_incl(vm, tok, ifdef_m != NULL);
                note_cccc_decides(ci, cccc_decides(vm, tok));
                ci->settled  = settled;
                tok = skip_line(vm, tok->next->next);
                if (!ifdef_m)
                    tok = skip_cond_incl(vm, start, tok);
                break;
            }
            case PP_IFNDEF: {
                Macro *ifndef_m = find_macro(vm, tok->next);
                if (ifndef_m)
                    ifndef_m->use_count++;
                CondIncl *ci = push_cond_incl(vm, tok, ifndef_m == NULL);
                note_cccc_decides(ci, cccc_decides(vm, tok));
                ci->settled  = settled;
                tok = skip_line(vm, tok->next->next);
                if (ifndef_m)
                    tok = skip_cond_incl(vm, start, tok);
                break;
            }
            case PP_ELIF:
                if (!vm->compiler.cond_incl)
                    error_tok(vm, start, "stray #elif without matching #if");
                if (vm->compiler.cond_incl->ctx == IN_ELSE)
                    error_tok(vm, start, "stray #elif after #else");
                vm->compiler.cond_incl->ctx = IN_ELIF;
                note_cccc_decides(vm->compiler.cond_incl,
                                  cccc_decides(vm, tok));
                if (!vm->compiler.cond_incl->included &&
                    eval_const_expr(vm, &tok, tok))
                    vm->compiler.cond_incl->included = true;
                else
                    tok = skip_cond_incl(vm, start, tok);
                break;
            case PP_ELIFDEF: {
                if (!vm->compiler.cond_incl)
                    error_tok(vm, start, "stray #elifdef without matching #if");
                if (vm->compiler.cond_incl->ctx == IN_ELSE)
                    error_tok(vm, start, "stray #elifdef after #else");
                vm->compiler.cond_incl->ctx = IN_ELIF;
                note_cccc_decides(vm->compiler.cond_incl,
                                  cccc_decides(vm, tok));
                Macro *elifdef_m            = find_macro(vm, tok->next);
                if (elifdef_m)
                    elifdef_m->use_count++;
                tok = skip_line(vm, tok->next->next);
                if (!vm->compiler.cond_incl->included && elifdef_m)
                    vm->compiler.cond_incl->included = true;
                else
                    tok = skip_cond_incl(vm, start, tok);
                break;
            }
            case PP_ELIFNDEF: {
                if (!vm->compiler.cond_incl)
                    error_tok(vm, start,
                              "stray #elifndef without matching #if");
                if (vm->compiler.cond_incl->ctx == IN_ELSE)
                    error_tok(vm, start, "stray #elifndef after #else");
                vm->compiler.cond_incl->ctx = IN_ELIF;
                note_cccc_decides(vm->compiler.cond_incl,
                                  cccc_decides(vm, tok));
                Macro *elifndef_m           = find_macro(vm, tok->next);
                if (elifndef_m)
                    elifndef_m->use_count++;
                tok = skip_line(vm, tok->next->next);
                if (!vm->compiler.cond_incl->included && !elifndef_m)
                    vm->compiler.cond_incl->included = true;
                else
                    tok = skip_cond_incl(vm, start, tok);
                break;
            }
            case PP_ELSE:
                if (!vm->compiler.cond_incl)
                    error_tok(vm, start, "stray #else without matching #if");
                if (vm->compiler.cond_incl->ctx == IN_ELSE)
                    error_tok(vm, start, "stray #else after previous #else");
                vm->compiler.cond_incl->ctx = IN_ELSE;
                tok                         = skip_line(vm, tok->next);
                if (vm->compiler.cond_incl->included)
                    tok = skip_cond_incl(vm, start, tok);
                else
                    release_line(vm, start, tok);
                break;
            case PP_ENDIF:
                if (!vm->compiler.cond_incl)
                    error_tok(vm, start, "stray #endif without matching #if");
                vm->compiler.cond_incl = vm->compiler.cond_incl->next;
                tok                    = skip_line(vm, tok->next);
                release_line(vm, start, tok);
                break;
            case PP_LINE:
                read_line_marker(vm, &tok, tok->next);
                break;
            case PP_PRAGMA:
                vm->compiler.pp_brace_depth = brace_depth;
                tok = handle_pragma_body(vm, tok->next, NULL, &cur);
                break;
            case PP_EMBED:
                if (vm->compiler.c_std < CCCC_STD_C23)
                    error_tok(vm, tok, "'#embed' is not available before C23");
                tok = handle_embed_directive(vm, tok->next, start, false);
                break;
            case PP_ERROR: {
                Token *msg_end;
                Token *msg  = copy_line(vm, &msg_end, tok->next);
                char  *text = join_tokens(vm, msg, NULL, NULL);
                if (text && text[0])
                    error_tok(vm, tok, "%s", text);
                else
                    error_tok(vm, tok, "#error directive");
                break;
            }
            case PP_WARNING: {
                Token *msg_end;
                Token *msg  = copy_line(vm, &msg_end, tok->next);
                char  *text = join_tokens(vm, msg, NULL, NULL);
                if (text && text[0])
                    warn_tok(vm, tok, CCCC_WARN_CPP, "%s", text);
                else
                    warn_tok(vm, tok, CCCC_WARN_CPP, "#warning directive");
                tok = msg_end;
                break;
            }
            default:
                // `#`-only line is legal (null directive).
                if (tok->at_bol)
                    continue;
                error_tok(vm, tok, "invalid preprocessor directive '%.*s'",
                          tok->len, tok->loc);
        }
    }

    if (block.open)
        cur = emit_block_end(vm, &block, cur, tok,
                             brace_depth == 0 && at_decl_start(cur, &head));
    cur->next = tok;
    return head.next;
}

// (Re)define standard-dependent predefined macros from vm->compiler.c_std.
// This function is authoritative and idempotent — it can be called more than
// once (e.g. first with the default inside cc_init, then again after the user's
// -std= flag (long form: --std=) is parsed) and always produces the complete
// correct state.
void define_std_macros(VirtualMachine *vm) {
    // GCC's inline model: C99 semantics from C99 on, GNU89 semantics before.
    // System headers pick their `extern inline` spelling from these.
    bool c99 = vm->compiler.c_std != CCCC_STD_C89;
    undef_macro(vm, c99 ? "__GNUC_GNU_INLINE__" : "__GNUC_STDC_INLINE__");
    define_macro(vm, c99 ? "__GNUC_STDC_INLINE__" : "__GNUC_GNU_INLINE__", "1");

    const char *v;
    switch (vm->compiler.c_std) {
        case CCCC_STD_C89:
            undef_macro(vm, "__STDC_VERSION__");
            return;
        case CCCC_STD_C99:
            v = "199901L";
            break;
        case CCCC_STD_C11:
            v = "201112L";
            break;
        case CCCC_STD_C23:
            v = "202311L";
            break;
        case CCCC_STD_C17:
        default:
            v = "201710L";
            break;
    }
    define_macro(vm, "__STDC_VERSION__", (char *)v);
}

// `name` may carry a parameter list (`-D'F(x,y)=x+y'`), making the macro
// function-like.
void define_macro(VirtualMachine *vm, char *name, char *buf) {
    Token *tok    = tokenize(vm, new_file(vm, "<built-in>", 1, buf));
    char  *lparen = strchr(name, '(');
    if (!lparen) {
        add_macro(vm, name, strlen(name), true, tok, NULL);
        return;
    }

    Token *params_tok =
        tokenize(vm, new_file(vm, "<command line>", 1, lparen));
    char       *va_args_name = NULL;
    Token      *rest;
    MacroParam *params =
        read_macro_params(vm, &rest, params_tok->next, &va_args_name);
    if (rest->kind != TK_EOF)
        error_tok(vm, rest, "extra tokens after the macro parameter list");

    Macro *m = add_macro(vm, name, (int)(lparen - name), false, tok, NULL);
    m->params       = params;
    m->va_args_name = va_args_name;
}

char *cc_object_macro_text(VirtualMachine *vm, const char *name) {
    Macro *m = hashmap_get2(&vm->compiler.macros, (char *)name, strlen(name));
    if (!m || !m->is_objlike || m->handler || !m->body)
        return NULL;
    return join_tokens(vm, m->body, NULL, NULL);
}

// `name` may carry a parameter list (`-U'F(x)'`); only the name counts.
void undef_macro(VirtualMachine *vm, char *name) {
    int len = (int)strcspn(name, "(");
    if (vm->compiler.warnings & CCCC_WARN_UNUSED_MACROS) {
        Macro *m = hashmap_get2(&vm->compiler.macros, name, len);
        if (m && !m->handler && m->use_count == 0 && m->define_tok &&
            m->define_tok->file && !m->define_tok->file->is_system_header &&
            !hashmap_get(&vm->compiler.guard_macros, m->name))
            warn_tok(vm, m->define_tok, CCCC_WARN_UNUSED_MACROS,
                     "macro '%s' defined but not used", m->name);
    }
    hashmap_delete2(&vm->compiler.macros, name, len);
    note_macro_change(vm, name, len, &undefined_macro);
}

static Macro *add_builtin(VirtualMachine *vm, char *name,
                          macro_handler_fn *fn) {
    Macro *m   = add_macro(vm, name, strlen(name), true, NULL, NULL);
    m->handler = fn;
    return m;
}

static void add_pp_operator(VirtualMachine *vm, char *name) {
    add_macro(vm, name, strlen(name), true, NULL, NULL)->is_pp_operator = true;
}

static Token *file_macro(VirtualMachine *vm, Token *tmpl) {
    while (tmpl->origin)
        tmpl = tmpl->origin;
    return new_str_token(vm, tmpl->file->display_name, tmpl);
}

static Token *line_macro(VirtualMachine *vm, Token *tmpl) {
    while (tmpl->origin)
        tmpl = tmpl->origin;
    int i = tmpl->line_no + tmpl->file->line_delta;
    return new_num_token(vm, i, tmpl);
}

// __COUNTER__ is expanded to serial values starting from 0.
static Token *counter_macro(VirtualMachine *vm, Token *tmpl) {
    return new_num_token(vm, vm->compiler.counter_macro_value++, tmpl);
}

// __TIMESTAMP__ is expanded to a string describing the last
// modification time of the current file. E.g.
// "Fri Jul 24 01:32:50 2020"
static Token *timestamp_macro(VirtualMachine *vm, Token *tmpl) {
    struct stat st;
    if (stat(tmpl->file->name, &st) != 0)
        return new_str_token(vm, "??? ??? ?? ??:??:?? ????", tmpl);

    char buf[30];
    ctime_r(&st.st_mtime, buf);
    buf[24] = '\0';
    return new_str_token(vm, buf, tmpl);
}

// __DATE__ is expanded to the current date, e.g. "May 17 2020".
static char *format_date(VirtualMachine *vm, struct tm *tm) {
    static char mon[][4] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };

    return arena_format(vm, "\"%s %2d %d\"", mon[tm->tm_mon], tm->tm_mday,
                        tm->tm_year + 1900);
}

// __TIME__ is expanded to the current time, e.g. "13:34:03".
static char *format_time(VirtualMachine *vm, struct tm *tm) {
    return arena_format(vm, "\"%02d:%02d:%02d\"", tm->tm_hour, tm->tm_min,
                        tm->tm_sec);
}

// Inject the real host <fenv.h> constants as predefined macros so
// include/fenv.h (which guest programs see) can define FE_* in terms of
// these instead of hardcoding one platform's bit values. src/stdlib/fenv.c's
// wrap_fe*() functions pass FE_* straight through to the real host libc, so
// the guest header's constants MUST match whatever <fenv.h> this binary was
// actually compiled against on this machine -- they cannot be baked into
// the bundled include/fenv.h and expected to be correct on every platform
//.
static void init_fenv_macros(VirtualMachine *vm) {
    define_macro(vm, "__CCCC_FE_INVALID__", arena_format(vm, "%d", FE_INVALID));
    define_macro(vm, "__CCCC_FE_DIVBYZERO__",
                 arena_format(vm, "%d", FE_DIVBYZERO));
    define_macro(vm, "__CCCC_FE_OVERFLOW__",
                 arena_format(vm, "%d", FE_OVERFLOW));
    define_macro(vm, "__CCCC_FE_UNDERFLOW__",
                 arena_format(vm, "%d", FE_UNDERFLOW));
    define_macro(vm, "__CCCC_FE_INEXACT__", arena_format(vm, "%d", FE_INEXACT));
    // Host FE_ALL_EXCEPT verbatim -- NOT the OR of the five named exceptions
    // above, since some platforms (x86) include additional bits (e.g.
    // FE_DENORMAL) that have no portable C name.
    define_macro(vm, "__CCCC_FE_ALL_EXCEPT__",
                 arena_format(vm, "%d", FE_ALL_EXCEPT));
    define_macro(vm, "__CCCC_FE_TONEAREST__",
                 arena_format(vm, "%d", FE_TONEAREST));
    define_macro(vm, "__CCCC_FE_DOWNWARD__",
                 arena_format(vm, "%d", FE_DOWNWARD));
    define_macro(vm, "__CCCC_FE_UPWARD__", arena_format(vm, "%d", FE_UPWARD));
    define_macro(vm, "__CCCC_FE_TOWARDZERO__",
                 arena_format(vm, "%d", FE_TOWARDZERO));
    // Sizes drive fexcept_t/fenv_t's guest typedefs -- fexcept_t is 2 bytes
    // on macOS/arm64 but the guest header previously hardcoded `unsigned
    // int` (4 bytes), leaving the top half of fegetexceptflag()'s output
    // object uninitialized.
    define_macro(vm, "__CCCC_SIZEOF_FEXCEPT_T__",
                 arena_format(vm, "%d", (int)sizeof(fexcept_t)));
    define_macro(vm, "__CCCC_SIZEOF_FENV_T__",
                 arena_format(vm, "%d", (int)sizeof(fenv_t)));
}

// EILSEQ is the one C23 error code whose value differs between macOS and
// Linux, so it comes from the host <errno.h> this binary was built against.
static void init_errno_macros(VirtualMachine *vm) {
    define_macro(vm, "__CCCC_EILSEQ__", arena_format(vm, "%d", EILSEQ));
}

// The host <stdio.h> sizes include/stdio.h repeats: fpos_t is 8 bytes on macOS
// and 16 on glibc, L_tmpnam is 1024 and 20, and a buffer sized by the guest's
// constant must hold what the host function writes.
static void init_stdio_macros(VirtualMachine *vm) {
#define S(name, v) define_macro(vm, "__CCCC_" name "__", arena_format(vm, "%d", (int)(v)))
    S("BUFSIZ", BUFSIZ);
    S("FILENAME_MAX", FILENAME_MAX);
    S("FOPEN_MAX", FOPEN_MAX);
    S("L_tmpnam", L_tmpnam);
    S("TMP_MAX", TMP_MAX);
    S("SIZEOF_FPOS_T", sizeof(fpos_t));
#undef S
}

// Inject the real host <dlfcn.h> RTLD_* values, so include/dlfcn.h (which
// guest programs see) can define these in terms of __CCCC_RTLD_*__ instead
// of a hand-maintained #ifdef __APPLE__ / #else table. was exactly
// this failure mode: RTLD_LOCAL/RTLD_GLOBAL were hardcoded at glibc's values
// unconditionally, so on macOS a guest asking for RTLD_GLOBAL (glibc 0x100)
// actually passed RTLD_FIRST (Darwin's own 0x100) to the real host
// dlopen() -- a different flag entirely, not just a different number for
// the same flag. Same reasoning as init_errno_macros/init_fenv_macros
// above: deriving every value from this binary's own
// compile-time <dlfcn.h> makes hand-transcription errors structurally
// impossible.
//
// Flags with no equivalent on the host libdl (RTLD_FIRST on Linux,
// RTLD_DEEPBIND/RTLD_BINDING_MASK on macOS) are simply never injected, so
// the guest macro stays undefined and using it is a compile error -- the
// no-lossy-emulation policy, not a silently wrong integer.
//
// Deliberately NOT injected: the dlsym() pseudo-handles (RTLD_NEXT,
// RTLD_DEFAULT, RTLD_SELF, RTLD_MAIN_ONLY). cccc_rt_dlsym (src/core/vm.c)
// resolves its first argument through the VM's own dynamic-library
// registry token table, not a raw host handle, so a pseudo-handle would
// fail there ("invalid dynamic library handle") while working natively --
// a new VM/native divergence, exactly what removed for dlclose.
static void init_dlfcn_macros(VirtualMachine *vm) {
#if !defined(_WIN32) && !defined(_WIN64)
#define D(name)                                                                \
    define_macro(vm, "__CCCC_" #name "__", arena_format(vm, "%d", name))
    D(RTLD_LAZY);
    D(RTLD_NOW);
    D(RTLD_LOCAL);
    D(RTLD_GLOBAL);
#ifdef RTLD_NOLOAD
    D(RTLD_NOLOAD);
#endif
#ifdef RTLD_NODELETE
    D(RTLD_NODELETE);
#endif
#ifdef RTLD_FIRST        /* macOS only */
    D(RTLD_FIRST);
#endif
#ifdef RTLD_DEEPBIND     /* glibc only */
    D(RTLD_DEEPBIND);
#endif
#ifdef RTLD_BINDING_MASK /* glibc only */
    D(RTLD_BINDING_MASK);
#endif
#undef D
#endif
}

// Host POSIX constants and opaque-type sizes for the bundled POSIX headers.
// The headers redefine each in terms of __CCCC_<NAME>__, so a value is the
// host's by construction; a name the host lacks is never defined and using it
// is a compile error.
static void init_posix_macros(VirtualMachine *vm) {
#if !defined(_WIN32) && !defined(_WIN64)
#define P(name)                                                                \
    define_macro(vm, "__CCCC_" #name "__", arena_format(vm, "%d", (int)(name)));
#include "posix_consts.inc"
#undef P
#define SZ(name, type)                                                         \
    define_macro(vm, "__CCCC_SIZEOF_" name "__",                               \
                 arena_format(vm, "%d", (int)sizeof(type)));                   \
    define_macro(vm, "__CCCC_ALIGNOF_" name "__",                              \
                 arena_format(vm, "%d", (int)_Alignof(type)))
    SZ("POSIX_SPAWN_FILE_ACTIONS_T", posix_spawn_file_actions_t);
    SZ("POSIX_SPAWNATTR_T", posix_spawnattr_t);
    SZ("PTHREAD_ATTR_T", pthread_attr_t);
    SZ("PTHREAD_MUTEX_T", pthread_mutex_t);
    SZ("PTHREAD_MUTEXATTR_T", pthread_mutexattr_t);
    SZ("PTHREAD_COND_T", pthread_cond_t);
    SZ("PTHREAD_CONDATTR_T", pthread_condattr_t);
    SZ("PTHREAD_RWLOCK_T", pthread_rwlock_t);
    SZ("PTHREAD_RWLOCKATTR_T", pthread_rwlockattr_t);
#ifdef __APPLE__
    SZ("PTHREAD_ONCE_T", pthread_once_t);
#else
    SZ("PTHREAD_BARRIER_T", pthread_barrier_t);
    SZ("PTHREAD_BARRIERATTR_T", pthread_barrierattr_t);
#endif
#undef SZ
#else
    (void)vm;
#endif
}

typedef struct {
    const char *stem; // INT64 -> __INT64_TYPE__, __INT64_MAX__, ...
    const char *type;
    int         bits;
    bool        is_signed;
    const char *len; // printf length modifier
    bool        fmt; // emit __<stem>_FMT*__
    bool        c_suffix;
} PredefInt;

static void define_predef_int(VirtualMachine *vm, const PredefInt *t) {
    uint64_t    max    = t->is_signed ? (UINT64_MAX >> (65 - t->bits))
                                      : (UINT64_MAX >> (64 - t->bits));
    const bool  ll     = !strcmp(t->type, "long long");
    const char *suffix =
        t->bits == 64 ? (t->is_signed ? (ll ? "LL" : "L") : (ll ? "ULL" : "UL"))
                      : (!t->is_signed && t->bits == 32 ? "U" : "");
    char       *name;

#define PD(field, value)                                                       \
    (name = arena_format(vm, "__%s_" field "__", t->stem),                     \
     define_macro(vm, name, value))
    PD("TYPE",
       arena_format(vm, "%s%s", t->is_signed ? "" : "unsigned ", t->type));
    PD("WIDTH", arena_format(vm, "%d", t->bits));
    PD("MAX", arena_format(vm, "%llu%s", (unsigned long long)max, suffix));
    if (!t->fmt) {
        if (t->is_signed) {
            PD("MIN", arena_format(vm, "(-__%s_MAX__ - 1)", t->stem));
        } else {
            PD("MIN", "0U");
        }
    }
    if (t->fmt) {
        if (t->is_signed) {
            PD("FMTd", arena_format(vm, "\"%sd\"", t->len));
            PD("FMTi", arena_format(vm, "\"%si\"", t->len));
        } else {
            PD("FMTo", arena_format(vm, "\"%so\"", t->len));
            PD("FMTu", arena_format(vm, "\"%su\"", t->len));
            PD("FMTx", arena_format(vm, "\"%sx\"", t->len));
            PD("FMTX", arena_format(vm, "\"%sX\"", t->len));
        }
    }
    if (t->c_suffix)
        PD("C_SUFFIX", (char *)suffix);
#undef PD
}

typedef struct {
    const char *prefix, *suffix;
    const char *mant_dig, *dig, *decimal_dig, *min_exp, *max_exp, *min_10_exp,
        *max_10_exp, *max, *min, *epsilon, *denorm_min;
} PredefFloat;

// Mirrors include/float.h (long double is double-precision on every target).
static void define_predef_float(VirtualMachine *vm, const PredefFloat *f) {
#define PF(field, value)                                                       \
    define_macro(vm, arena_format(vm, "__%s_" field "__", f->prefix), value)
#define PFV(field, value) PF(field, arena_format(vm, "%s%s", value, f->suffix))
    PF("MANT_DIG", (char *)f->mant_dig);
    PF("DIG", (char *)f->dig);
    PF("DECIMAL_DIG", (char *)f->decimal_dig);
    PF("MIN_EXP", (char *)f->min_exp);
    PF("MAX_EXP", (char *)f->max_exp);
    PF("MIN_10_EXP", (char *)f->min_10_exp);
    PF("MAX_10_EXP", (char *)f->max_10_exp);
    PFV("MAX", f->max);
    PFV("NORM_MAX", f->max);
    PFV("MIN", f->min);
    PFV("EPSILON", f->epsilon);
    PFV("DENORM_MIN", f->denorm_min);
    PF("HAS_DENORM", "1");
    PF("HAS_INFINITY", "1");
    PF("HAS_QUIET_NAN", "1");
#undef PFV
#undef PF
}

// Target ABI facts (type limits/widths/names, float characteristics,
// endianness) taken from cccc's own type model and bundled headers, not from
// the host compiler. Names mirror gcc/clang so SDK and vendored headers that
// key on them (libkern/OSByteOrder.h, dmon.h) resolve.
static void init_target_macros(VirtualMachine *vm) {
    static const PredefInt ints[] = {
        {"INT8", "signed char", 8, true, "hh", true, true},
        {"UINT8", "char", 8, false, "hh", true, true},
        {"INT16", "short", 16, true, "h", true, true},
        {"UINT16", "short", 16, false, "h", true, true},
        {"INT32", "int", 32, true, "", true, true},
        {"UINT32", "int", 32, false, "", true, true},
    // The macOS SDK spells int64_t `long long`.
#ifdef __APPLE__
        {"INT64", "long long", 64, true, "ll", true, true},
        {"UINT64", "long long", 64, false, "ll", true, true},
#else
        {"INT64", "long", 64, true, "l", true, true},
        {"UINT64", "long", 64, false, "l", true, true},
#endif
        {"INTMAX", "long", 64, true, "l", true, true},
        {"UINTMAX", "long", 64, false, "l", true, true},
        {"INTPTR", "long", 64, true, "l", true, false},
        {"UINTPTR", "long", 64, false, "l", true, false},
        {"PTRDIFF", "long", 64, true, "l", true, false},
        {"SIZE", "long", 64, false, "l", true, false},
        {"SIG_ATOMIC", "int", 32, true, "", false, false},
        {"WINT", "int", 32, false, "", false, false},
#if defined(__linux__) && defined(__aarch64__)
        {"WCHAR", "int", 32, false, "", false, false},
#else
        {"WCHAR", "int", 32, true, "", false, false},
#endif
    };
    for (size_t i = 0; i < sizeof ints / sizeof *ints; i++)
        define_predef_int(vm, &ints[i]);

    define_macro(vm, "__CHAR16_TYPE__", "unsigned short");
    define_macro(vm, "__CHAR32_TYPE__", "unsigned int");
    define_macro(vm, "__CHAR_BIT__", "8");
    define_macro(vm, "__BOOL_WIDTH__", "1");
    define_macro(vm, "__SCHAR_MAX__", "127");
    define_macro(vm, "__SHRT_MAX__", "32767");
    define_macro(vm, "__INT_MAX__", "2147483647");
    define_macro(vm, "__LONG_MAX__", "9223372036854775807L");
    define_macro(vm, "__LONG_LONG_MAX__", "9223372036854775807LL");
    define_macro(vm, "__SHRT_WIDTH__", "16");
    define_macro(vm, "__INT_WIDTH__", "32");
    define_macro(vm, "__LONG_WIDTH__", "64");
    define_macro(vm, "__LLONG_WIDTH__", "64");
    define_macro(vm, "__POINTER_WIDTH__", "64");
    define_macro(vm, "__SIZEOF_WCHAR_T__", "4");
    define_macro(vm, "__SIZEOF_WINT_T__", "4");
    define_macro(vm, "__PTRDIFF_TYPE__", "long");
    define_macro(vm, "__INTPTR_TYPE__", "long");
#if defined(__APPLE__) && defined(__aarch64__)
    define_macro(vm, "__BIGGEST_ALIGNMENT__", "8");
#else
    define_macro(vm, "__BIGGEST_ALIGNMENT__", "16");
#endif
#ifndef _WIN32
    define_macro(vm, "_LP64", "1");
#endif
    // include/limits.h BITINT_MAXWIDTH
    define_macro(vm, "__BITINT_MAXWIDTH__", "65535");
    define_macro(vm, "__STDC_EMBED_NOT_FOUND__", "0");
    define_macro(vm, "__STDC_EMBED_FOUND__", "1");
    define_macro(vm, "__STDC_EMBED_EMPTY__", "2");

    static const PredefFloat floats[] = {
        {"FLT", "F", "24", "6", "9", "(-125)", "128", "(-37)", "38",
         "3.40282347e+38", "1.17549435e-38", "1.19209290e-07",
         "1.40129846e-45"},
        {"DBL", "", "53", "15", "17", "(-1021)", "1024", "(-307)", "308",
         "1.7976931348623157e+308", "2.2250738585072014e-308",
         "2.2204460492503131e-16", "4.9406564584124654e-324"},
        {"LDBL", "L", "53", "15", "17", "(-1021)", "1024", "(-307)", "308",
         "1.7976931348623157e+308", "2.2250738585072014e-308",
         "2.2204460492503131e-16", "4.9406564584124654e-324"},
        {"FLT16", "F16", "11", "3", "5", "(-13)", "16", "(-4)", "4",
         "6.5504e+4", "6.103515625e-5", "9.765625e-4", "5.9604644775390625e-8"},
    };
    for (size_t i = 0; i < sizeof floats / sizeof *floats; i++)
        define_predef_float(vm, &floats[i]);
    define_macro(vm, "__FLT_RADIX__", "2");
    define_macro(vm, "__FLT_EVAL_METHOD__", "0");
    define_macro(vm, "__DECIMAL_DIG__", "17");

    define_macro(vm, "__ORDER_LITTLE_ENDIAN__", "1234");
    define_macro(vm, "__ORDER_BIG_ENDIAN__", "4321");
    define_macro(vm, "__ORDER_PDP_ENDIAN__", "3412");
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    define_macro(vm, "__BYTE_ORDER__", "__ORDER_BIG_ENDIAN__");
#else
    define_macro(vm, "__BYTE_ORDER__", "__ORDER_LITTLE_ENDIAN__");
#endif

#ifdef __APPLE__
    // Apple's SDK headers (TargetConditionals.h, libkern/OSByteOrder.h) and
    // dmon.h select their platform branch on these.
#ifndef __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__
#define __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ 110000
#endif
#define CCCC_STR2(x) #x
#define CCCC_STR(x)  CCCC_STR2(x)
    define_macro(vm, "__MACH__", "1");
    define_macro(vm, "__APPLE_CC__", "6000");
    define_macro(vm, "__LITTLE_ENDIAN__", "1");
    define_macro(vm, "__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__",
                 CCCC_STR(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__));
    define_macro(vm, "__ENVIRONMENT_OS_VERSION_MIN_REQUIRED__",
                 CCCC_STR(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__));
#undef CCCC_STR
#undef CCCC_STR2
#endif
}

void init_macros(VirtualMachine *vm) {
    // Define predefined macros
    init_target_macros(vm);
    init_fenv_macros(vm);
    init_errno_macros(vm);
    init_stdio_macros(vm);
    init_dlfcn_macros(vm);
    init_posix_macros(vm);
    define_macro(vm, "__C99_MACRO_WITH_VA_ARGS", "1");
    define_macro(vm, "__SIZEOF_DOUBLE__", "8");
    define_macro(vm, "__SIZEOF_FLOAT__", "4");
    define_macro(vm, "__SIZEOF_INT__", "4");
    define_macro(vm, "__SIZEOF_INT128__", "16");
    // this used to be hardcoded "8" unconditionally -- already
    // inconsistent with sizeof(long double) (then hardcoded 16 in
    // src/core/type.c's ty_ldouble) on every platform before that fix, found
    // incidentally while fixing it. Now mirrors ty_ldouble's own platform
    // split so a guest `#if __SIZEOF_LONG_DOUBLE__ == N` agrees with the
    // real `sizeof(long double)` it's predicting.
#if defined(__APPLE__) && defined(__aarch64__)
    define_macro(vm, "__SIZEOF_LONG_DOUBLE__", "8");
#else
    define_macro(vm, "__SIZEOF_LONG_DOUBLE__", "16");
#endif
    define_macro(vm, "__SIZEOF_LONG_LONG__", "8");
    define_macro(vm, "__SIZEOF_LONG__", "8");
    define_macro(vm, "__SIZEOF_POINTER__", "8");
    define_macro(vm, "__SIZEOF_PTRDIFF_T__", "8");
    define_macro(vm, "__SIZEOF_SHORT__", "2");
    define_macro(vm, "__SIZEOF_SIZE_T__", "8");
    define_macro(vm, "__SIZE_TYPE__", "unsigned long");
    define_macro(vm, "__STDC_HOSTED__", "1");
    define_macro(vm, "__STDC_NO_COMPLEX__", "1");
    define_macro(vm, "__STDC_UTF_16__", "1");
    define_macro(vm, "__STDC_UTF_32__", "1");
    // GCC's real __ATOMIC_* memory-order values, so a guest that compares them
    // sees what a real compiler gives. The VM runs every operation seq_cst;
    // a native build emits a constant order.
    define_macro(vm, "__ATOMIC_RELAXED", "0");
    define_macro(vm, "__ATOMIC_CONSUME", "1");
    define_macro(vm, "__ATOMIC_ACQUIRE", "2");
    define_macro(vm, "__ATOMIC_RELEASE", "3");
    define_macro(vm, "__ATOMIC_ACQ_REL", "4");
    define_macro(vm, "__ATOMIC_SEQ_CST", "5");
    define_std_macros(vm);
    define_macro(vm, "__STDC__", "1");
    define_macro(vm, "__USER_LABEL_PREFIX__", "");
    define_macro(vm, "__const__", "const");
    define_macro(vm, "__inline", "inline");
    define_macro(vm, "__inline__", "inline");
    define_macro(vm, "__signed__", "signed");
    define_macro(vm, "__signed", "signed");
    define_macro(vm, "__volatile__", "volatile");
    define_macro(vm, "__CCCC__", "1");

    // Same republishing for the libcurl knob: lets guest code (and tests)
    // tell URL #include/#embed-capable builds apart.
#ifdef CCCC_HAS_CURL
    define_macro(vm, "__CCCC_HAS_CURL__", "1");
#endif

    static char *const pp_operators[] = {
        "__has_include",       "__has_include_next",
        "__has_embed",         "__has_feature",
        "__has_extension",     "__has_attribute",
        "__has_builtin",       "__has_c_attribute",
        "__has_cpp_attribute", "__has_declspec_attribute",
        "__has_warning"};
    for (size_t i = 0; i < sizeof pp_operators / sizeof *pp_operators; i++)
        add_pp_operator(vm, pp_operators[i]);

    // GCC compatibility macros for system headers
    // Claim GCC 4.2.1 compatibility (minimum version for modern headers)
    define_macro(vm, "__GNUC__", "4");
    define_macro(vm, "__GNUC_MINOR__", "2");
    define_macro(vm, "__GNUC_PATCHLEVEL__", "1");

    // __builtin_va_list - system headers typedef va_list to this. Naming
    // <stdarg.h>'s own tagged struct keeps va_list one type whichever header
    // is included first.
    define_macro(vm, "__builtin_va_list", "struct __cccc_va_list");
    define_macro(vm, "__gnuc_va_list", "struct __cccc_va_list");

    // Strip __attribute__ specifications from system headers since CCCC parser
    // doesn't handle all attribute positions. Attributes are used for
    // optimization hints and documentation, not required for correct
    // compilation.

    // GCC extension keyword — expands to nothing; silences pedantic warnings
    // in GCC-targeting headers that use __extension__ to suppress diagnostics.
    define_macro(vm, "__extension__", "");

    // Architecture macros - pass through from host compiler
#if defined(__x86_64__) || defined(__x86_64) || defined(__amd64__) ||          \
    defined(__amd64)
    define_macro(vm, "__x86_64__", "1");
    define_macro(vm, "__x86_64", "1");
    define_macro(vm, "__amd64__", "1");
    define_macro(vm, "__amd64", "1");
    define_macro(vm, "__LP64__", "1");
#endif
#if defined(__aarch64__) || defined(__arm64__)
    define_macro(vm, "__aarch64__", "1");
    define_macro(vm, "__arm64__", "1");
    define_macro(vm, "__LP64__", "1");
#endif
#if defined(__i386__) || defined(__i386)
    define_macro(vm, "__i386__", "1");
    define_macro(vm, "__i386", "1");
#endif

#ifdef _MSC_VER
#if defined(_M_AMD64)
    define_macro(vm, "ARCH_X64", "1");
#elif defined(_M_IX86)
    define_macro(vm, "ARCH_X86", "1");
#elif defined(_M_ARM64)
    define_macro(vm, "ARCH_ARM64", "1");
#elif defined(_M_ARM)
    define_macro(vm, "ARCH_ARM32", "1");
#elif defined(_M_IA64)
    define_macro(vm, "ARCH_IA64", "1");
#endif
#endif

#ifdef __clang__
#if defined(__amd64__) || defined(__amd64) || defined(__x86_64__) ||           \
    defined(__x86_64)
    define_macro(vm, "ARCH_X64", "1");
#elif defined(i386) || defined(__i386) || defined(__i386__)
    define_macro(vm, "ARCH_X86", "1");
#elif defined(__aarch64__)
    define_macro(vm, "ARCH_ARM64", "1");
#elif defined(__arm__)
    define_macro(vm, "ARCH_ARM32", "1");
#elif defined(__ia64__)
    define_macro(vm, "ARCH_IA64", "1");
#endif
#endif

#if defined(__GNUC__) || defined(__GNUG__)
#if defined(__amd64__) || defined(__amd64) || defined(__x86_64__) ||           \
    defined(__x86_64)
    define_macro(vm, "ARCH_X64", "1");
#elif defined(i386) || defined(__i386) || defined(__i386__)
    define_macro(vm, "ARCH_X86", "1");
#elif defined(__aarch64__)
    define_macro(vm, "ARCH_ARM64", "1");
#elif defined(__arm__)
    define_macro(vm, "ARCH_ARM32", "1");
#elif defined(__ia64__)
    define_macro(vm, "ARCH_IA64", "1");
#endif
#endif

#ifdef _WIN32
    define_macro(vm, "_WIN32", "1");
#endif
#ifdef _WIN64
    define_macro(vm, "_WIN64", "1");
#endif

#ifdef __linux__
    define_macro(vm, "__linux__", "1");
    define_macro(vm, "PLATFORM_LINUX", "1");
#endif
#ifdef __APPLE__
    define_macro(vm, "__APPLE__", "1");
    define_macro(vm, "__DARWIN_64_BIT_INO_T", "1");
#endif
#ifdef __FreeBSD__
    define_macro(vm, "__FreeBSD__", "1");
    define_macro(vm, "PLATFORM_FREEBSD", "1");
#endif
#ifdef __NetBSD__
    define_macro(vm, "__NetBSD__", "1");
    define_macro(vm, "PLATFORM_NETBSD", "1");
#endif
#ifdef __OpenBSD__
    define_macro(vm, "__OpenBSD__", "1");
    define_macro(vm, "PLATFORM_OPENBSD", "1");
#endif
#ifdef __sun
    define_macro(vm, "__sun", "1");
    define_macro(vm, "PLATFORM_SOLARIS", "1");
#endif
#ifdef __unix__
    define_macro(vm, "__unix__", "1");
    define_macro(vm, "PLATFORM_UNIX", "1");
#endif

    add_builtin(vm, "__FILE__", file_macro);
    add_builtin(vm, "__LINE__", line_macro);
    add_builtin(vm, "__COUNTER__", counter_macro);
    add_builtin(vm, "__TIMESTAMP__", timestamp_macro);

    time_t     now = time(NULL);
    struct tm *tm  = localtime(&now);
    define_macro(vm, "__DATE__", format_date(vm, tm));
    define_macro(vm, "__TIME__", format_time(vm, tm));
}

// Defines the mode macro for the active mode, __CCCC_BUILD_MODE__ or
// __CCCC_TEST_MODE__ (`mode_macro`), or __CCCC_COMP_MODE__ when it is NULL.
void init_mode_macros(VirtualMachine *vm, const char *mode_macro) {
    define_macro(vm, (char *)(mode_macro ? mode_macro : "__CCCC_COMP_MODE__"), "1");
}

typedef enum {
    STR_NONE,
    STR_UTF8,
    STR_UTF16,
    STR_UTF32,
    STR_WIDE,
} StringKind;

static StringKind getStringKind(Token *tok) {
    if (strncmp(tok->loc, "u8", 2) == 0)
        return STR_UTF8;

    switch (tok->loc[0]) {
        case '"':
            return STR_NONE;
        case 'u':
            return STR_UTF16;
        case 'U':
            return STR_UTF32;
        case 'L':
            return STR_WIDE;
    }
    unreachable();
    return -1;
}

// Concatenate adjacent string literals into a single string literal
// as per the C spec.
static void join_adjacent_string_literals(VirtualMachine *vm, Token *tok) {
    // First pass: If regular string literals are adjacent to wide
    // string literals, regular string literals are converted to a wide
    // type before concatenation. In this pass, we do the conversion.
    for (Token *tok1 = tok; tok1->kind != TK_EOF;) {
        if (tok1->kind != TK_STR || tok1->next->kind != TK_STR) {
            tok1 = tok1->next;
            continue;
        }

        StringKind kind   = getStringKind(tok1);
        Type      *basety = tok_lit(tok1)->ty->base;

        for (Token *t = tok1->next; t->kind == TK_STR; t = t->next) {
            StringKind k = getStringKind(t);
            if (kind == STR_NONE) {
                kind   = k;
                basety = tok_lit(t)->ty->base;
            } else if (k != STR_NONE && kind != k) {
                error_tok(vm, t,
                          "unsupported non-standard concatenation of string "
                          "literals");
            }
        }

        if (kind == STR_UTF8)
            for (Token *t = tok1; t->kind == TK_STR; t = t->next) {
                cc_require_utf8(vm, t);
                tok_lit_mut(vm, t)->ty =
                    array_of(vm, basety, tok_lit(t)->ty->array_len);
            }

        if (basety->size > 1)
            for (Token *t = tok1; t->kind == TK_STR; t = t->next)
                if (tok_lit(t)->ty->base->size == 1)
                    *t = *tokenize_string_literal(vm, t, basety);

        while (tok1->kind == TK_STR)
            tok1 = tok1->next;
    }

    // Second pass: concatenate adjacent string literals.
    for (Token *tok1 = tok; tok1->kind != TK_EOF;) {
        if (tok1->kind != TK_STR || tok1->next->kind != TK_STR) {
            tok1 = tok1->next;
            continue;
        }

        Token *tok2 = tok1->next;
        while (tok2->kind == TK_STR)
            tok2 = tok2->next;

        int len = tok_lit(tok1)->ty->array_len;
        for (Token *t = tok1->next; t != tok2; t = t->next)
            len = len + tok_lit(t)->ty->array_len - 1;

        char *buf =
            arena_alloc(&vm->compiler.parser_arena, tok_lit(tok1)->ty->base->size * len);
        memset(buf, 0, tok_lit(tok1)->ty->base->size * len);

        int i = 0;
        for (Token *t = tok1; t != tok2; t = t->next) {
            memcpy(buf + i, tok_lit(t)->str, tok_lit(t)->ty->size);
            i = i + tok_lit(t)->ty->size - tok_lit(t)->ty->base->size;
        }

        *tok1      = *copy_token(vm, tok1);
        tok_lit_mut(vm, tok1)->ty   = array_of(vm, tok_lit(tok1)->ty->base, len);
        tok_lit_mut(vm, tok1)->str  = buf;
        tok1->next = tok2;
        tok1       = tok2;
    }
}

// Entry point function of the preprocessor.
static int warn_unused_macro_cb(char *key, int keylen, void *val,
                                void *user_data) {
    (void)key;
    (void)keylen;
    VirtualMachine *vm = (VirtualMachine *)user_data;
    Macro          *m  = (Macro *)val;
    if (!m->handler && m->use_count == 0 && m->define_tok &&
        m->define_tok->file && !m->define_tok->file->is_system_header &&
        !hashmap_get(&vm->compiler.guard_macros, m->name))
        warn_tok(vm, m->define_tok, CCCC_WARN_UNUSED_MACROS,
                 "macro '%s' defined but not used", m->name);
    return 0;
}

// Collapses a run of backtick text into its first token: the texts are joined
// by newlines and the later tokens move to `pieces`. A reader name starts a new
// run.
void cc_join_adjacent_raw_text(VirtualMachine *vm, Token *tok) {
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if (tok->kind != TK_RAW || tok_lit(tok)->body)
            continue;

        size_t len  = strlen(tok_lit(tok)->str);
        Token *last = tok;
        while (last->next->kind == TK_RAW && !tok_lit(last->next)->name_len) {
            last           = last->next;
            cc_finalize_line(last);
            len           += 1 + strlen(tok_lit(last)->str);
        }
        if (last == tok)
            continue;

        char *text = arena_alloc(&vm->compiler.parser_arena, len + 1);
        char *out  = stpcpy(text, tok_lit(tok)->str);
        for (Token *t = tok; t != last;) {
            t      = t->next;
            *out++ = '\n';
            out    = stpcpy(out, tok_lit(t)->str);
        }

        // Expansion output may be joined onto a run that is already joined;
        // its pieces can be shared, so they are copied.
        Token  head = {0};
        Token *end  = &head;
        for (Token *t = tok_lit(tok)->pieces; t; t = t->next) {
            end = end->next =
                arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
            token_assign(vm, end, t);
        }
        end->next                    = tok->next;
        tok_lit_mut(vm, tok)->str    = text;
        tok_lit_mut(vm, tok)->pieces = head.next;
        tok->next                    = last->next;
        last->next                   = NULL;
    }
}

void cc_join_adjacent_literals(VirtualMachine *vm, Token *tok) {
    join_adjacent_string_literals(vm, tok);
    cc_join_adjacent_raw_text(vm, tok);
}

void cc_finish_pp_tokens(VirtualMachine *vm, Token *tok) {
    convert_pp_tokens(vm, tok);
    join_adjacent_string_literals(vm, tok);
    cc_join_adjacent_raw_text(vm, tok);
}

Token *preprocess(VirtualMachine *vm, Token *tok) {
    // Anything may have changed the table since the last file.
    vm->compiler.macro_view = NULL;
    tok = preprocess2(vm, tok);
    // Bare comptime entries (no begin/end, runs to EOF) are silently closed.
    // begin/end entries that reach EOF without an explicit close are errors.
    while (vm->compiler.comptime.ctx_stack_len > 0 && !ctx_top(vm)->needs_end)
        ctx_pop(vm);
    if (vm->compiler.comptime.ctx_stack_len > 0) {
        ComptimeCtxEntry *top = ctx_top(vm);
        error_tok(vm, top->open_tok,
                  top->type == CTX_EMIT ? "unclosed #pragma cccc emit begin"
                  : top->type == CTX_SHARED
                      ? "unclosed #pragma cccc shared begin"
                      : "unclosed #pragma cccc comptime begin");
    }
    if (vm->compiler.test.suite_stack_len > 0)
        error_tok(vm, vm->compiler.test.suite_len_stack[0].open_tok,
                  "unclosed #pragma cccc suite begin");
    if (vm->compiler.cond_incl) {
        Token      *ci_tok = vm->compiler.cond_incl->tok;
        const char *hint   = "";
        if (ci_tok->file && ci_tok->file->name &&
            ci_tok->file->is_cccc_api)
            hint = "\n  hint: embedded reflection.h may be truncated — run "
                   "`make` to rebuild ./cccc";
        error_tok(vm, ci_tok,
                  "unterminated conditional directive (started with #%.*s)%s",
                  ci_tok->len, ci_tok->loc, hint);
    }
    if ((vm->compiler.warnings & CCCC_WARN_UNUSED_MACROS) &&
        !vm->compiler.comptime.in_macro_mode)
        hashmap_foreach(&vm->compiler.macros, warn_unused_macro_cb, vm);
    cc_finish_pp_tokens(vm, tok);

    for (Token *t = tok; t; t = t->next)
        cc_finalize_line(t);
    return tok;
}

// A pragma, __COUNTER__ or the like, which a look at the value would run.
static bool has_effect(VirtualMachine *vm, Macro *m, HashMap *seen) {
    if (m->handler)
        return true;
    if (hashmap_get(seen, m->name))
        return false;
    hashmap_put(seen, m->name, m);
    for (Token *t = m->body; t && t->kind != TK_EOF; t = t->next) {
        if (equal(t, "_Pragma") || equal(t, "__pragma"))
            return true;
        Macro *inner = find_macro(vm, t);
        if (inner && has_effect(vm, inner, seen))
            return true;
    }
    return false;
}

bool cc_macro_has_effect(VirtualMachine *vm, const char *name) {
    Macro  *m      = hashmap_get(&vm->compiler.macros, name);
    HashMap seen   = {0};
    bool    effect = m && has_effect(vm, m, &seen);
    hashmap_deinit(&seen);
    return effect;
}

typedef struct {
    void (*fn)(void *, char *, Token *, bool);
    void *user;
} MacroVisit;

static int visit_macro(char *key, int keylen, void *val, void *user_data) {
    (void)key, (void)keylen;
    Macro      *m = val;
    MacroVisit *v = user_data;
    if (m->define_tok && !m->handler && !m->is_guard)
        v->fn(v->user, m->name, m->define_tok, !m->is_objlike);
    return 0;
}

void cc_foreach_macro(VirtualMachine *vm,
                      void (*fn)(void *user, char *name, Token *at,
                                 bool is_function_like),
                      void *user) {
    MacroVisit v = {fn, user};
    hashmap_foreach(&vm->compiler.macros, visit_macro, &v);
}

// Expands object- and function-like macros of the live macro table in `tok`
// (the debugger's `fix` text). Directives are rejected.
Token *cc_expand_macros_only(VirtualMachine *vm, Token *tok) {
    for (Token *t = tok; t && t->kind != TK_EOF; t = t->next)
        if (is_hash(t))
            error_tok(vm, t, "directives are not supported here");
    tok = preprocess2(vm, tok);
    cc_finish_pp_tokens(vm, tok);
    for (Token *t = tok; t; t = t->next)
        cc_finalize_line(t);
    return tok;
}

// ---------------------------------------------------------------------------
// cc_parse_test_flags — parse a whitespace-separated CLI-flag string from
// [[cccc::test(flags = "...")]] into a CcTestFlagsDelta for per-test
// recompilation.  Supports:
//   optimisation levels (-O/-On/--optimize=N)
//   individual CCCCFlags runtime flags (-fthread-safety, -V, -g, etc.)
//   warning flags (-W*, -Wno-*, -Werror, -Werror=*, -Wno-error=*)
//   optimisation-pass flags (-f<pass>, -fno-<pass>)
//
// Unknown or malformed flags are reported via error_tok() at src_tok's
// source location and terminate compilation.
// ---------------------------------------------------------------------------
void cc_parse_test_flags(VirtualMachine *vm, Token *src_tok,
                         const char *flags_str, const char *test_name,
                         CcTestFlagsDelta *out) {
    memset(out, 0, sizeof(*out));

    if (!flags_str || !*flags_str)
        return;

    char *buf = strdup(flags_str);
    char *p   = buf;

    while (*p) {
        // Skip leading whitespace
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
            p++;
        if (!*p)
            break;

        // Delimit this token
        char *tok = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r')
            p++;
        if (*p)
            *p++ = '\0';

#define SET_FLAG(bit)                                                          \
    do {                                                                       \
        out->or_bits  |= (uint32_t)(bit);                                      \
        out->set_mask |= (uint32_t)(bit);                                      \
    } while (0)
        if (strlen(tok) == 2 && tok[0] == '-' && tok[1] >= '0' &&
            tok[1] <= '3') {
            // A level replaces the detectors chosen so far.
            uint32_t level = cc_safety_level_bits(tok[1] - '0');
            out->or_bits   = (out->or_bits & ~(uint32_t)CCCC_SAFETY_DETECTORS) |
                           (level & CCCC_SAFETY_DETECTORS);
            out->set_mask |= CCCC_SAFETY_DETECTORS;
            if (level & CCCC_VM_HEAP)
                SET_FLAG(CCCC_VM_HEAP);
        } else if (strncmp(tok, "--safety=", 9) == 0) {
            uint32_t flags = out->or_bits;
            char     bad[64];
            if (!cc_safety_apply_list(tok + 9, &flags, &out->set_mask, bad,
                                      sizeof bad))
                error_tok(vm, src_tok,
                          "test '%s': unknown --safety detector '%s'",
                          test_name ? test_name : "?", bad);
            out->or_bits = flags;
        } else if (strcmp(tok, "-fthread-safety") == 0) {
            SET_FLAG(CCCC_THREAD_SAFETY);
        } else if (strcmp(tok, "-V") == 0 ||
                   strcmp(tok, "--require-vm-heap") == 0) {
            // Test-dialect only: -V/--require-vm-heap means "this test
            // requires the VM heap" (force it on). Deliberately NOT the CLI's
            // -fno-vm-heap, which means the opposite (disable the heap) --
            // accepting it here would silently force the heap on for a test
            // that asked to disable it.
            SET_FLAG(CCCC_VM_HEAP);
        } else if (strcmp(tok, "-g") == 0 || strcmp(tok, "--debug") == 0) {
            SET_FLAG(CCCC_ENABLE_DEBUGGER);
        } else if (strcmp(tok, "--ffi-errors-fatal") == 0) {
            SET_FLAG(CCCC_FFI_ERRORS_FATAL);
        } else if (strcmp(tok, "-ftrap-fp-divzero") == 0) {
            SET_FLAG(CCCC_TRAP_FP_DIVZERO);
        } else if (strncmp(tok, "--ffi-allow=", 12) == 0) {
            const char *name = tok + 12;
            if (*name) {
                out->ffi_allow = realloc(
                    out->ffi_allow, sizeof(*out->ffi_allow) *
                                        (size_t)(out->ffi_allow_count + 1));
                if (!out->ffi_allow)
                    error("cc_parse_test_flags: realloc failed");
                out->ffi_allow[out->ffi_allow_count++] = strdup(name);
            }
#undef SET_FLAG

            // --- warning flags: -W*, -Wno-*, -Werror, -Werror=*,
            // -Wno-error=* ---
        } else if (strncmp(tok, "-W", 2) == 0) {
            const char *arg = tok + 2; // everything after "-W"
            if (strcmp(arg, "error") == 0) {
                out->warn_as_errors     = true;
                out->warn_as_errors_set = true;
            } else if (strncmp(arg, "error=", 6) == 0) {
                const char *name = arg + 6;
                uint64_t    mask = cccc_warning_mask_for_name(name);
                if (!cccc_warning_is_known(name) || cccc_warning_is_group_name(name)) {
                    char bad[256];
                    snprintf(bad, sizeof(bad), "%s", tok);
                    free(buf);
                    error_tok(vm, src_tok,
                              "[[cccc::test]] flags=\"...\": unknown warning"
                              " option '%s' in test '%s'",
                              bad, test_name ? test_name : "?");
                }
                out->warn_or            |= mask;
                out->warn_mask          |= mask;
                out->warn_errors_or     |= mask;
                out->warn_errors_mask   |= mask;
                out->warn_as_errors_set  = true;
            } else if (strncmp(arg, "no-error=", 9) == 0) {
                const char *name = arg + 9;
                uint64_t    mask = cccc_warning_mask_for_name(name);
                if (!cccc_warning_is_known(name) || cccc_warning_is_group_name(name)) {
                    char bad[256];
                    snprintf(bad, sizeof(bad), "%s", tok);
                    free(buf);
                    error_tok(vm, src_tok,
                              "[[cccc::test]] flags=\"...\": unknown warning"
                              " option '%s' in test '%s'",
                              bad, test_name ? test_name : "?");
                }
                out->warn_errors_or     &= ~mask;
                out->warn_errors_mask   |= mask;
                out->warn_as_errors_set  = true;
            } else {
                bool        disable = (strncmp(arg, "no-", 3) == 0);
                const char *name    = disable ? arg + 3 : arg;
                uint64_t    mask    = cccc_warning_mask_for_name(name);
                if (!cccc_warning_is_known(name)) {
                    char bad[256];
                    snprintf(bad, sizeof(bad), "%s", tok);
                    free(buf);
                    error_tok(vm, src_tok,
                              "[[cccc::test]] flags=\"...\": unknown warning"
                              " option '%s' in test '%s'",
                              bad, test_name ? test_name : "?");
                }
                if (disable) {
                    out->warn_or   &= ~mask;
                    out->warn_mask |= mask;
                } else {
                    out->warn_or   |= mask;
                    out->warn_mask |= mask;
                }
            }

        } else if (strncmp(tok, "--comptime-allow", 16) == 0) {
            free(buf);
            error_tok(vm, src_tok,
                      "[[cccc::test]] flags=\"...\": --comptime-allow is "
                      "only accepted on the command line or in a trusted "
                      "config (test '%s')",
                      test_name ? test_name : "?");
        } else {
            // Copy tok before freeing buf (tok points into buf).
            char bad[256];
            snprintf(bad, sizeof(bad), "%s", tok);
            free(buf);
            error_tok(vm, src_tok,
                      "[[cccc::test]] flags=\"...\": unknown flag '%s'"
                      " in test '%s'",
                      bad, test_name ? test_name : "?");
        }
    }

    free(buf);
}
