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

// Interactive top-level read-eval-print loop, distinct from
// the breakpoint-time debugger REPL in src/cccc/debugger.c.
//
// Architecture summary (see docs/repl.md for the
// user-facing description):
//   - One VM and one persistent global Scope live for the whole session.
//     parse() is called exactly once, on an empty token stream, to enter
//     the global scope and declare builtins; every later line is parsed
//     directly against that same scope (see cc_parse_repl_unit, src/parse.c)
//     so declarations accumulate exactly like typing more source into an
//     already-open translation unit.
//   - Each declaration or expression on a line is classified by its first
//     token (is_decl_start, consulting the live typedef table).
//   - Declarations are compiled incrementally with cc_repl_compile_new
//     (src/codegen.c), which never rewrites already-compiled globals or
//     functions -- unlike a full recompile, this keeps runtime mutations
//     and any addresses computed by earlier lines valid.
//   - Expressions are wrapped in a synthetic zero-argument function (built
//     via the same __builtin_ast_* API [[cccc::comptime]] macros use to
//     splice code, see src/cccc/reflection.c), compiled the same incremental
//     way, executed once on the VM, and its typed result is printed. The
//     wrapper Obj is then unlinked from vm->compiler.globals and its code
//     and data given back (cc_code_discard); a wrapper that stores outside
//     its own locals, calls a user function or returns a pointer to the
//     caller keeps its string literals and blocks (cc_wrapper_is_confined).
//   - A failed parse rolls back the scope/globals list to a snapshot taken
//     before the line was parsed, via vm->error_jmp_buf (see
//     cc_expr_snapshot/cc_expr_snapshot_restore, declared in tooling.h).

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "debug.h"
#include "host.h"
#include "tooling.h"
#include "tooling.h"
#include "./watch.h"
#include <ctype.h>
#include <setjmp.h>

#if defined(_WIN32)
#include <io.h>
#define CCCC_ISATTY _isatty
#define CCCC_FILENO _fileno
#else
#include <poll.h>
#include <unistd.h>
#define CCCC_ISATTY isatty
#define CCCC_FILENO fileno
#endif

#ifndef _WIN32
#include "linenoise.h"
#include <errno.h>
#include <signal.h>
#endif

// AST-builder / gensym entry points (src/cccc/reflection.c). They read
// __builtin_current_vm, which cc_init seeds for the whole compile.
#define CCCC_REFLECTION_PROTOTYPES_ONLY
#define __CCCC_TAG(n) n
#include "../include/cccc/reflection.h"

#define REPL_PROMPT      "cccc> "
#define REPL_CONT_PROMPT "  ... "

// ---------------------------------------------------------------------
// Line input: interactive (linenoise on a terminal, plain fgets otherwise) or
// a file being fed in by :load.
// ---------------------------------------------------------------------

typedef struct {
    char *(*next)(void       *ctx,
                  const char *prompt); // malloc'd line, or NULL at EOF
    void           *ctx;
    VirtualMachine *vm;    // whose block pragmas hold a unit open, or NULL
    bool            file;  // ends, so a unit may run to its end
    int             lines; // read so far
    int             start; // the line the last unit starts on
} LineSource;

// --watch: saves to :load-ed files are applied while the prompt waits.
static VirtualMachine *repl_watch_vm;

static void repl_apply_watch(void) {
    if (repl_watch_vm && cc_safe_point_pending) {
        cc_safe_point_pending = 0;
        cc_watch_apply(repl_watch_vm);
    }
}

#ifndef _WIN32
// Waits for input on stdin, applying saves meanwhile. stdin is unbuffered
// under --watch so poll() sees every byte fgets would.
static void repl_wait_stdin(const char *prompt) {
    for (;;) {
        struct pollfd p = {.fd = CCCC_FILENO(stdin), .events = POLLIN};
        if (poll(&p, 1, 100) != 0)
            return;
        if (cc_safe_point_pending) {
            fputs("\n", stdout);
            repl_apply_watch();
            fputs(prompt, stdout);
            fflush(stdout);
        }
    }
}
#endif

#ifndef _WIN32
// Edits one line on the terminal. Input is awaited in short slices so --watch
// saves apply while the prompt is up; the half-typed line is hidden around the
// message and redrawn after it.
static char *repl_edit_line(const char *prompt) {
    static char buf[65536];
    struct linenoiseState ls;
    if (linenoiseEditStart(&ls, -1, -1, buf, sizeof(buf), prompt) == -1)
        return NULL;
    char *line;
    for (;;) {
        struct pollfd p = {.fd = CCCC_FILENO(stdin), .events = POLLIN};
        int n = poll(&p, 1, 100);
        if (n < 0 && errno != EINTR) {
            line = NULL;
            errno = EIO;
            break;
        }
        if (n <= 0) {
            if (repl_watch_vm && cc_safe_point_pending) {
                linenoiseHide(&ls);
                repl_apply_watch();
                linenoiseShow(&ls);
            }
            continue;
        }
        errno = 0; // a NULL from end-of-input leaves errno untouched
        line  = linenoiseEditFeed(&ls);
        if (line != linenoiseEditMore)
            break;
    }
    linenoiseEditStop(&ls);
    if (line) {
        if (*line)
            linenoiseHistoryAdd(line);
        return line;
    }
    if (errno == EAGAIN) {
        // Ctrl-C: the terminal is restored, so the default action applies.
        raise(SIGINT);
        return strdup("");
    }
    return NULL; // Ctrl-D or an I/O error
}
#endif

static char *repl_read_stdin_line(void *ctx, const char *prompt) {
    (void)ctx;
    repl_apply_watch();
#ifndef _WIN32
    // Only a real terminal gets line editing; on a pipe it would echo every
    // byte it reads, duplicating piped input in the output.
    if (CCCC_ISATTY(CCCC_FILENO(stdin)))
        return repl_edit_line(prompt);
#endif
    fputs(prompt, stdout);
    fflush(stdout);
#ifndef _WIN32
    if (repl_watch_vm)
        repl_wait_stdin(prompt);
#endif
    char buf[65536];
    if (!fgets(buf, sizeof(buf), stdin))
        return NULL;
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n')
        buf[len - 1] = '\0';
    return strdup(buf);
}

static char *repl_read_file_line(void *ctx, const char *prompt) {
    (void)prompt;
    FILE *f = (FILE *)ctx;
    char  buf[65536];
    if (!fgets(buf, sizeof(buf), f))
        return NULL;
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n')
        buf[len - 1] = '\0';
    return strdup(buf);
}

// ---------------------------------------------------------------------
// Multi-line continuation: brace/paren/bracket balance, aware of strings,
// character literals, and comments so punctuation inside them is ignored.
// ---------------------------------------------------------------------

#define REPL_COND_DEPTH 64

typedef struct {
    int  depth;
    int  cond;      // open #if blocks
    bool directive; // the last logical line is a directive
    bool in_string, in_char, in_block_comment, escape;
    int  blocks;     // open block pragmas
    int  skip;       // the `cond` of an open `#if 0` group, or 0
    bool raw;        // in a reader block, whose text is not C
    bool to_end;     // a bare `#pragma cccc comptime`
    // `depth` at each open #if, so only one branch's brackets count.
    int  cond_depth[REPL_COND_DEPTH];
} BalanceState;

// The next word of a directive line, or NULL at its end.
static const char *directive_word(const char **p, size_t *len) {
    while (**p == ' ' || **p == '\t')
        (*p)++;
    *len = 0;
    while (isalnum((unsigned char)(*p)[*len]) || (*p)[*len] == '_')
        (*len)++;
    const char *word = *p;
    *p += *len;
    return *len ? word : NULL;
}

static bool word_is(const char *word, size_t len, const char *name) {
    return word && strlen(name) == len && !strncmp(word, name, len);
}

// Whether only spaces and a comment are left on the line.
static bool line_done(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r')
        p++;
    return !*p || *p == '\n' || (*p == '/' && (p[1] == '/' || p[1] == '*'));
}

// `p` is just past `#pragma`. Counts the block pragmas, the built-in ones and
// those of the session's handlers.
static void repl_scan_pragma(BalanceState *st, VirtualMachine *vm,
                             const char *p) {
    size_t      nlen, mlen, elen;
    const char *ns   = directive_word(&p, &nlen);
    const char *name = directive_word(&p, &mlen);
    if (word_is(ns, nlen, "cccc")) {
        if (word_is(name, mlen, "end")) {
            st->blocks--;
            return;
        }
        if (word_is(name, mlen, "reader")) {
            st->raw = directive_word(&p, &elen) && line_done(p);
            return;
        }
        if (word_is(name, mlen, "comptime") && line_done(p)) {
            st->to_end = true;
            return;
        }
        if (word_is(name, mlen, "comptime") || word_is(name, mlen, "emit") ||
            word_is(name, mlen, "shared") || word_is(name, mlen, "suite")) {
            const char *edge = directive_word(&p, &elen);
            if (word_is(edge, elen, "begin"))
                st->blocks++;
            else if (word_is(edge, elen, "end"))
                st->blocks--;
            return;
        }
    }
    const char *edge = directive_word(&p, &elen);
    if (!vm || !ns || !name || !edge)
        return;
    for (SyntaxReg *r = vm->compiler.pragma_regs; r; r = r->next) {
        if (!r->block || !cc_syntax_reg_applies(r, CC_SESSION_INPUT) ||
            !word_is(ns, nlen, r->ns) || !word_is(name, mlen, r->pragma))
            continue;
        if (word_is(edge, elen, "begin"))
            st->blocks++;
        else if (word_is(edge, elen, "end"))
            st->blocks--;
        return;
    }
}

// `p` is just past a line's '#'.
static void repl_scan_directive(BalanceState *st, VirtualMachine *vm,
                                const char *p) {
    size_t      len;
    const char *word = directive_word(&p, &len);
    if (word_is(word, len, "if") || word_is(word, len, "ifdef") ||
        word_is(word, len, "ifndef")) {
        if (st->cond >= 0 && st->cond < REPL_COND_DEPTH)
            st->cond_depth[st->cond] = st->depth;
        st->cond++;
        const char *q = p;
        size_t      vlen;
        const char *value = directive_word(&q, &vlen);
        if (!st->skip && word_is(word, len, "if") &&
            word_is(value, vlen, "0") && line_done(q))
            st->skip = st->cond;
    } else if (word_is(word, len, "else") || word_is(word, len, "elif") ||
               word_is(word, len, "elifdef") ||
               word_is(word, len, "elifndef")) {
        if (st->cond > 0 && st->cond <= REPL_COND_DEPTH)
            st->depth = st->cond_depth[st->cond - 1];
        if (st->skip == st->cond)
            st->skip = 0;
    } else if (word_is(word, len, "endif")) {
        if (st->skip == st->cond)
            st->skip = 0;
        st->cond--;
    } else if (word_is(word, len, "pragma") && !st->skip) {
        repl_scan_pragma(st, vm, p);
    }
}

// Past the reader block's line at `p`, ending the block at its `end`.
static const char *repl_scan_raw(BalanceState *st, const char *p) {
    const char *q = p;
    size_t      len;
    while (*q == ' ' || *q == '\t')
        q++;
    if (*q == '#') {
        q++;
        const char *w = directive_word(&q, &len);
        if (word_is(w, len, "pragma")) {
            w = directive_word(&q, &len);
            if (word_is(w, len, "cccc")) {
                w = directive_word(&q, &len);
                if (word_is(w, len, "end") && line_done(q))
                    st->raw = false;
            }
        }
    }
    const char *eol = strchr(p, '\n');
    return eol ? eol : p + strlen(p);
}

// Re-scan the whole accumulated buffer from scratch each time (REPL input is
// small, so this is cheap) rather than trying to resume an incremental scan
// across line-append boundaries.
static void repl_scan_balance(BalanceState *st, VirtualMachine *vm,
                              const char *buf) {
    memset(st, 0, sizeof(*st));
    bool in_line_comment = false;
    bool line_start      = true;
    for (const char *p = buf; *p; p++) {
        if (st->raw && (p == buf || p[-1] == '\n')) {
            p = repl_scan_raw(st, p);
            if (!*p)
                break;
            line_start = true;
            continue;
        }
        char c = *p;
        if (c == '\n') {
            in_line_comment = false;
            line_start      = p == buf || p[-1] != '\\';
            // An unspliced literal in a directive or a skipped block ends here.
            if (line_start && (st->directive || st->cond > 0))
                st->in_string = st->in_char = st->escape = false;
            if (line_start && !st->in_block_comment)
                st->directive = false;
            continue;
        }
        if (line_start && c != ' ' && c != '\t') {
            line_start = false;
            if (c == '#' && !st->in_block_comment && !st->in_string) {
                st->directive = true;
                repl_scan_directive(st, vm, p + 1);
                continue;
            }
        }
        if (in_line_comment)
            continue;
        if (st->in_block_comment) {
            if (c == '*' && p[1] == '/') {
                st->in_block_comment = false;
                p++;
            }
            continue;
        }
        if (st->in_string) {
            if (st->escape) {
                st->escape = false;
                continue;
            }
            if (c == '\\') {
                st->escape = true;
                continue;
            }
            if (c == '"')
                st->in_string = false;
            continue;
        }
        if (st->in_char) {
            if (st->escape) {
                st->escape = false;
                continue;
            }
            if (c == '\\') {
                st->escape = true;
                continue;
            }
            if (c == '\'')
                st->in_char = false;
            continue;
        }
        if (c == '/' && p[1] == '/') {
            in_line_comment = true;
            p++;
            continue;
        }
        if (c == '/' && p[1] == '*') {
            st->in_block_comment = true;
            p++;
            continue;
        }
        if (c == '"') {
            st->in_string = true;
            continue;
        }
        if (c == '\'') {
            st->in_char = true;
            continue;
        }
        if (st->directive)
            continue;
        if (c == '{' || c == '(' || c == '[')
            st->depth++;
        else if (c == '}' || c == ')' || c == ']')
            st->depth--;
    }
}

// A line holding only attributes, which belong to the declaration below.
static bool attributes_only(const char *line) {
    while (*line == ' ' || *line == '\t')
        line++;
    if (strncmp(line, "[[", 2) && *line != '@' &&
        strncmp(line, "__attribute__", 13))
        return false;
    return !strpbrk(line, ";{}");
}

// Read one logical unit of input: one or more lines, newline-joined,
// continuing while braces/parens/brackets are unbalanced, an #if block, a
// string/char literal or a block comment is still open, or the line ends with
// an explicit '\' continuation. Returns a malloc'd buffer (caller frees), or
// NULL at EOF with nothing accumulated yet.
//
// When allow_commands is set, a ':'-prefixed first line is returned as-is
// (verbatim, un-accumulated) so the caller can dispatch it as a session
// command; :load'ed files pass allow_commands=false so a stray ':' in a file
// is just parsed (and will error) rather than swallowed as a command.
static char *repl_read_unit(LineSource *src, bool interactive,
                            bool allow_commands) {
    char  *buf     = NULL;
    size_t buf_len = 0;
    bool   first   = true;
    src->start     = src->lines + 1;

    for (;;) {
        const char *prompt =
            interactive ? (first ? REPL_PROMPT : REPL_CONT_PROMPT) : "";
        char *line = src->next(src->ctx, prompt);
        if (!line) {
            if (!buf)
                return NULL;
            break; // EOF mid-continuation: submit whatever was accumulated
        }
        src->lines++;

        if (first && allow_commands && line[0] == ':') {
            free(buf);
            return line;
        }

        size_t line_len      = strlen(line);
        bool   explicit_cont = (line_len > 0 && line[line_len - 1] == '\\') ||
                             attributes_only(line);

        size_t sep = (buf_len > 0) ? 1 : 0; // room for the joining '\n'
        buf        = realloc(buf, buf_len + sep + line_len + 1);
        if (sep)
            buf[buf_len] = '\n';
        memcpy(buf + buf_len + sep, line, line_len + 1);
        buf_len += sep + line_len;
        free(line);
        first = false;

        BalanceState st;
        repl_scan_balance(&st, src->vm, buf);
        if (!explicit_cont && st.depth <= 0 && st.cond <= 0 && !st.in_string &&
            !st.in_char && !st.in_block_comment && st.blocks <= 0 && !st.raw &&
            !(st.to_end && src->file))
            break;
    }
    return buf;
}

// ---------------------------------------------------------------------
// Persistent global-scope snapshot / rollback.
//
// CcExprSnapshot/cc_expr_snapshot*/cc_expr_exec_wrapper are declared in
// tooling.h and shared with the debugger's conditional breakpoint evaluator
// (src/cccc/debugger.c, ticket 113), which faces the same problem: compile a
// synthesized one-off expression against the live scope, and either keep it
// or roll back on failure.
// ---------------------------------------------------------------------

// hashmap_snapshot/hashmap_restore (src/core/hashmap.c) assume an *owning* map
// -- they deep-copy and later free each entry's key. The global scope's
// var_map/tag_map are populated via hashmap_put_borrowed/hashmap_put2_borrowed
// (see push_scope/push_tag_scope, src/parse.c), whose keys are arena pointers
// with the same borrowed-and-never-freed convention as leave_scope's
// hashmap_deinit_borrowed. Using the owning snapshot/restore on a borrowed
// map would try to free() an arena pointer and abort. These variants copy
// only the bucket *array* (which insertions do mutate/reallocate) and never
// touch key memory, matching the borrowed convention.
static HashMap repl_hashmap_snapshot_borrowed(const HashMap *map) {
    HashMap snap = *map;
    if (map->capacity > 0) {
        snap.buckets = malloc((size_t)map->capacity * sizeof(HashEntry));
        if (!snap.buckets) {
            fprintf(stderr,
                    "FATAL: out of memory in repl_hashmap_snapshot_borrowed\n");
            exit(1);
        }
        memcpy(snap.buckets, map->buckets,
               (size_t)map->capacity * sizeof(HashEntry));
    }
    return snap;
}

static void repl_hashmap_discard_borrowed(HashMap *snap) {
    free(snap->buckets);
}

static void repl_hashmap_restore_borrowed(HashMap *map, HashMap snapshot) {
    free(map->buckets); // only the bucket array is owned; keys are borrowed
    *map = snapshot;
}

static void repl_save_global(CcExprSnapshot *snap, Obj *o) {
    // Doubles at each power of two.
    if (!(snap->num_uninit & (snap->num_uninit - 1))) {
        int cap      = snap->num_uninit ? snap->num_uninit * 2 : 1;
        snap->uninit = realloc(snap->uninit, (size_t)cap * sizeof *snap->uninit);
        if (!snap->uninit)
            error("out of memory for a snapshot");
    }
    CcSavedGlobal *g = &snap->uninit[snap->num_uninit++];
    *g = (CcSavedGlobal){.obj  = o,
                         .saved = *o,
                         .attr = *obj_attr(o),
                         .init = *obj_init(o)};
}

CcScopeMarks cc_input_scopes_mark(VirtualMachine *vm) {
    CcTooling   *tl = cc_tooling(vm);
    CcScopeMarks m  = {.n = tl->input_scope_count};
    if (!m.n)
        return m;
    m.v = calloc((size_t)m.n, sizeof *m.v);
    if (!m.v)
        error("out of memory for a snapshot");
    for (int i = 0; i < m.n; i++) {
        Scope *sc = tl->input_scopes[i];
        if (!sc)
            continue;
        m.v[i] = (CcScopeMark){repl_hashmap_snapshot_borrowed(&sc->var_map),
                               repl_hashmap_snapshot_borrowed(&sc->tag_map),
                               sc->vars, sc->tags};
    }
    return m;
}

void cc_input_scopes_discard(CcScopeMarks *m) {
    for (int i = 0; i < m->n; i++) {
        repl_hashmap_discard_borrowed(&m->v[i].var_map);
        repl_hashmap_discard_borrowed(&m->v[i].tag_map);
    }
    free(m->v);
    *m = (CcScopeMarks){0};
}

void cc_input_scopes_restore(VirtualMachine *vm, CcScopeMarks *m) {
    for (int i = 0; i < m->n; i++) {
        Scope *sc = cc_tooling(vm)->input_scopes[i];
        if (!sc)
            continue;
        repl_hashmap_restore_borrowed(&sc->var_map, m->v[i].var_map);
        repl_hashmap_restore_borrowed(&sc->tag_map, m->v[i].tag_map);
        sc->vars = m->v[i].vars;
        sc->tags = m->v[i].tags;
    }
    free(m->v);
    *m = (CcScopeMarks){0};
}

CcExprSnapshot cc_expr_snapshot(VirtualMachine *vm) {
    Scope         *sc = vm->compiler.scope;
    CcExprSnapshot snap;
    snap.scope        = sc;
    snap.transient    = cc_parse_transient_save(vm);
    snap.var_map_snap = repl_hashmap_snapshot_borrowed(&sc->var_map);
    snap.tag_map_snap = repl_hashmap_snapshot_borrowed(&sc->tag_map);
    snap.vars_head    = sc->vars;
    snap.tags_head    = sc->tags;
    snap.operators    = sc->operators;
    snap.overloads    = sc->overloads;
    snap.globals_head = vm->compiler.globals;
    snap.locals_head  = vm->compiler.locals;
    snap.bodiless     = NULL;
    snap.num_bodiless = 0;
    snap.uninit       = NULL;
    snap.num_uninit   = 0;
    snap.tls_size      = vm->tls_template_size;
    snap.unsized_slots = vm->unsized_slots;
    for (Obj *o = snap.globals_head; o; o = o->next) {
        if (!o->is_function && !o->init_data)
            repl_save_global(&snap, o);
        if (!o->is_function || o->is_definition || obj_fn(o)->body)
            continue;
        // Doubles at each power of two.
        if (!(snap.num_bodiless & (snap.num_bodiless - 1))) {
            int cap       = snap.num_bodiless ? snap.num_bodiless * 2 : 1;
            snap.bodiless = realloc(snap.bodiless, (size_t)cap * sizeof(Obj *));
            if (!snap.bodiless)
                error("out of memory for a snapshot");
        }
        snap.bodiless[snap.num_bodiless++] = o;
    }
    return snap;
}

// Discard a snapshot taken for a unit that succeeded -- just frees the
// (now-unneeded) copied bucket array.
void cc_expr_snapshot_discard(CcExprSnapshot *snap) {
    repl_hashmap_discard_borrowed(&snap->var_map_snap);
    repl_hashmap_discard_borrowed(&snap->tag_map_snap);
    free(snap->bodiless);
    free(snap->uninit);
}

// Restore scope/globals/locals to the state captured by cc_expr_snapshot,
// discarding anything the failed unit added. Obj/Node/scope-entry memory
// from the failed unit is arena-allocated and simply becomes unreachable
// rather than being freed (documented known limitation).
void cc_expr_snapshot_restore(VirtualMachine *vm, CcExprSnapshot *snap) {
    // The failed unit may have stopped inside a function's scope.
    Scope *sc = vm->compiler.scope = snap->scope;
    cc_parse_transient_restore(vm, &snap->transient);
    repl_hashmap_restore_borrowed(&sc->var_map, snap->var_map_snap);
    repl_hashmap_restore_borrowed(&sc->tag_map, snap->tag_map_snap);
    sc->vars             = snap->vars_head;
    sc->tags             = snap->tags_head;
    sc->operators        = snap->operators;
    sc->overloads        = snap->overloads;
    // Else a later declaration merges into the dropped, never-allocated Obj.
    for (Obj *o = vm->compiler.globals; o && o != snap->globals_head;
         o = o->next)
        if (hashmap_get(&vm->compiler.global_decl_map, o->name) == o)
            hashmap_delete(&vm->compiler.global_decl_map, o->name);
    vm->compiler.globals = snap->globals_head;
    for (int i = 0; i < snap->num_uninit; i++) {
        CcSavedGlobal *g = &snap->uninit[i];
        *g->obj          = g->saved;
        if (g->saved.ext_attr)
            *g->saved.ext_attr = g->attr;
        if (g->saved.ext_init)
            *g->saved.ext_init = g->init;
    }
    free(snap->uninit);
    vm->compiler.locals  = snap->locals_head;
    for (int i = 0; i < snap->num_bodiless; i++) {
        Obj *fn = snap->bodiless[i];
        if (!fn->is_definition && !obj_fn(fn)->body)
            continue;
        fn->is_definition             = false;
        fn->passes_ran                = false;
        obj_fn_mut(vm, fn)->body      = NULL;
        obj_fn_mut(vm, fn)->code_addr = 0;
    }
    free(snap->bodiless);
    cc_storage_rollback(vm, snap->tls_size, snap->unsized_slots);
}

Token *cc_session_preprocess(VirtualMachine *vm, const char *name,
                             const char *text, int line) {
    Token *tok = tokenize_string_at(vm, name, text, line);
    if (vm->compiler.skip_preprocess) {
        cc_finish_pp_tokens(vm, tok);
        cc_warn_line_comments(vm);
        return tok;
    }
    Token *out = preprocess(vm, tok);
    cc_warn_line_comments(vm);
    return out;
}

static void repl_print_pending_error(VirtualMachine *vm) {
    if (vm->error_message) {
        fputs(vm->error_message, stderr);
        vm->error_message = NULL;
    }
    if (vm->errors) {
        cc_print_all_errors(vm);
        cc_clear_errors(vm);
    }
}

// ---------------------------------------------------------------------
// Expression execution: run a compiled zero-argument wrapper function once
// on the persistent VM and read its result, mirroring the save/reset/run/
// restore pattern execute_macro_fn (src/cccc/macros.c) uses for comptime macro
// bodies -- but reading the *runtime* return registers (REG_A0 / FREG_A0)
// rather than a comptime AST-node result.
// ---------------------------------------------------------------------

bool cc_expr_exec_wrapper(VirtualMachine *vm, Obj *fn, long long *out_i,
                          double *out_f) {
    Pc         saved_pc = vm->pc;
    long long *saved_sp = vm->sp;
    long long *saved_bp = vm->bp;
    long long  saved_regs[NUM_REGS];
    memcpy(saved_regs, vm->regs, sizeof(saved_regs));
    FReg saved_fregs[NUM_REGS];
    memcpy(saved_fregs, vm->fregs, sizeof(saved_fregs));
    Obj *saved_current_fn = vm->compiler.current_fn;

    vm->sp                = vm->initial_sp;
    vm->bp                = vm->initial_bp;
    *(--vm->sp)           = 0; // sentinel return address
    vm->pc                = (Pc)obj_fn(fn)->code_addr;

    cc_running_vm         = vm;
    // A second level would stay held across a blocking call.
    bool held = cccc_gil_held(vm);
    if (!held)
        cccc_gil_acquire(vm);
    int rc = vm_eval(vm);
    // A fault stops short of the wrapper's return, or unwinds from a callback.
    bool faulted = vm->pc != CCCC_INVALID_PC || cccc_thread_faulted();
    cccc_thread_exit_end();
    if (!held)
        cccc_gil_release(vm);
    cc_running_vm = NULL;

    if (rc == CCCC_HOST_SIGNAL_RC)
        fprintf(stderr, "note: evaluation raised a host signal (%d)\n",
                vm->dbg.host_fault_signal);

    if (out_i)
        *out_i = vm->regs[REG_A0];
    if (out_f)
        *out_f = vm->fregs[FREG_A0].f64;

    vm->pc = saved_pc;
    vm->sp = saved_sp;
    vm->bp = saved_bp;
    memcpy(vm->regs, saved_regs, sizeof(saved_regs));
    memcpy(vm->fregs, saved_fregs, sizeof(saved_fregs));
    vm->compiler.current_fn = saved_current_fn;
    return !faulted;
}

// ---------------------------------------------------------------------
// Result formatting: scalars, enums, float/double, pointers (with char* as
// strings), and recursive struct/union/array formatting all
// go through the shared cc_dump_value_reg helper (src/core/dump.c), which the
// debugger's inspect/print commands are expected to adopt too (follow-up
// ticket). _BitInt (wider than 64 bits, returned via a multi-word buffer
// rather than a single register) and VLA results are not formatted.
// ---------------------------------------------------------------------

static void repl_print_result(VirtualMachine *vm, Type *ty, long long ival,
                              double fval) {
    if (!ty || ty->kind == TY_VOID)
        return;

    printf("(");
    cc_dump_type(stdout, ty);
    printf(") ");
    cc_dump_value_reg(stdout, vm, ty, ival, fval);
    printf("\n");
}

// ---------------------------------------------------------------------
// Session commands
// ---------------------------------------------------------------------

static void repl_print_help(void) {
    printf(
        "CCCC interactive REPL -- type C declarations or expressions.\n"
        "Declarations (variables, typedefs, structs, functions, ...) persist\n"
        "for the rest of the session. A bare expression is evaluated once and\n"
        "its typed result is printed.\n"
        "\n"
        "Session commands:\n"
        "  :help            show this message\n"
        "  :type <expr>     print the type of <expr> without evaluating it\n"
        "  :load <file>     read declarations/expressions from <file>\n"
        "  :reload <file>   re-read <file>, redefining the functions that "
        "changed\n"
        "  :quit            exit the REPL\n");
}

static void repl_cmd_type(VirtualMachine *vm, char *arg) {
    while (*arg == ' ' || *arg == '\t')
        arg++;
    if (!*arg) {
        fprintf(stderr, "usage: :type <expr>\n");
        return;
    }

    bool                entered = cccc_main_enter(vm);
    CcExprSnapshot      snap    = cc_expr_snapshot(vm);
    CcPreprocessorState pp      = cc_preprocessor_save(vm);
    jmp_buf             jb;
    jmp_buf            *saved_jmp_buf = vm->error_jmp_buf;
    vm->error_jmp_buf                 = &jb;

    MacroFn     *fns  = vm->compiler.comptime.macro_fns;
    ComptimeVar *vars = vm->compiler.comptime.comptime_vars;

    cc_session_comptime_begin(vm);
    if (setjmp(jb) == 0) {
        Token *tok = cc_session_preprocess(vm, "<repl:type>", arg, 1);
        if (vm->compiler.comptime.macro_fns != fns || vm->compiler.comptime.comptime_vars != vars)
            error_tok(vm, tok, ":type takes an expression, not a definition");
        Token *rest;
        Node  *n = cc_parse_expr(vm, &rest, tok);
        if (rest->kind != TK_EOF)
            error_tok(vm, rest, "unexpected token after expression: '%.*s'",
                      rest->len, rest->loc);
        add_type(vm, n);
        if (cc_find_comptime_call(vm, tok, NULL))
            cc_session_expand_macros(vm, vm->compiler.globals, &n);
        cc_session_comptime_end(vm);
        vm->error_jmp_buf = saved_jmp_buf;
        cc_expr_snapshot_discard(&snap);
        printf("=> ");
        cc_dump_type(stdout, n->ty);
        printf("\n");
    } else {
        vm->error_jmp_buf = saved_jmp_buf;
        repl_print_pending_error(vm);
        cc_session_comptime_end(vm);
        cc_expr_snapshot_restore(vm, &snap);
        vm->compiler.comptime.macro_fns     = fns;
        vm->compiler.comptime.comptime_vars = vars;
    }
    cc_preprocessor_restore(vm, pp);
    cccc_main_leave(vm, entered);
}

static void repl_process_unit(VirtualMachine *vm, const char *text);

// Name the units being compiled carry: the file under :load, so :reload finds
// what it defined.
static const char *repl_unit_name = CCCC_REPL_UNIT;
// The line of that file the unit starts on.
static int repl_unit_line = 1;

static void repl_cmd_reload(VirtualMachine *vm, char *arg) {
    while (*arg == ' ' || *arg == '\t')
        arg++;
    if (!*arg) {
        fprintf(stderr, "usage: :reload <file>\n");
        return;
    }
    cc_debug_reload(vm, arg);
}

int cc_repl_load_file(VirtualMachine *vm, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "error: could not open '%s': %s\n", path,
                strerror(errno));
        return 1;
    }

    LineSource src = {
        .next = repl_read_file_line, .ctx = f, .vm = vm, .file = true};
    // Files keep the name for the life of the session.
    repl_unit_name = arena_strdup(vm, path);
    CcRegionCarry regions  = cc_tooling(vm)->regions;
    cc_tooling(vm)->regions = (CcRegionCarry){.on = true};
    HashMap *outer_deps     = cc_deps_begin(vm, path);
    for (;;) {
        char *unit = repl_read_unit(&src, /*interactive=*/false,
                                    /*allow_commands=*/false);
        if (!unit)
            break;
        repl_unit_line = src.start;
        repl_process_unit(vm, unit);
        free(unit);
    }
    cc_deps_install(vm, path, outer_deps);
    cc_deps_commit(vm);
    jmp_buf  jb;
    jmp_buf *saved_jmp_buf = vm->error_jmp_buf;
    vm->error_jmp_buf      = &jb;
    if (setjmp(jb) == 0)
        cc_end_carried_regions(vm);
    else
        repl_print_pending_error(vm);
    vm->error_jmp_buf       = saved_jmp_buf;
    cc_tooling(vm)->regions = regions;
    repl_unit_name = CCCC_REPL_UNIT;
    repl_unit_line = 1;
    fclose(f);
    if (cc_watch_active()) {
        cc_watch_file(vm, path);
        cc_watch_arm();
    }
    return 0;
}

static void repl_cmd_load(VirtualMachine *vm, char *arg) {
    while (*arg == ' ' || *arg == '\t')
        arg++;
    if (!*arg) {
        fprintf(stderr, "usage: :load <file>\n");
        return;
    }
    cc_repl_load_file(vm, arg);
}

static char *repl_read_prompted_line(void *ctx, const char *unused) {
    (void)unused;
    return repl_read_stdin_line(NULL, (const char *)ctx);
}

// Reads one balanced unit (a function definition, say) from stdin for the
// debugger's `fix`, prompting with `prompt` on every line.
char *cc_repl_read_unit_stdin(const char *prompt) {
    LineSource src = {repl_read_prompted_line, (void *)prompt};
    return repl_read_unit(&src, false, false);
}

// ---------------------------------------------------------------------
// Core: parse + classify + (compile and) evaluate one unit of input.
// ---------------------------------------------------------------------

// The open file scope and declarations are the last input's. While a unit for
// an earlier one runs, that input's take their place.
typedef struct {
    bool    active;
    Scope  *scope, *file_scope;
    HashMap decls;
} InputSwap;

static void input_swap_in(VirtualMachine *vm, InputSwap *s, int input) {
    CcTooling *tl = cc_tooling(vm);
    if (input < 0 || input >= tl->input_scope_count ||
        input >= vm->compiler.input_macro_count || !tl->input_scopes[input] ||
        tl->input_scopes[input] == vm->compiler.scope)
        return;
    *s = (InputSwap){true, vm->compiler.scope, vm->compiler.runtime_file_scope,
                     vm->compiler.global_decl_map};
    vm->compiler.scope = tl->input_scopes[input];
    if (s->file_scope)
        vm->compiler.runtime_file_scope = vm->compiler.scope;
    HashMap decls = {0};
    for (VarScopeNode *v = vm->compiler.scope->vars; v; v = v->next)
        if (v->var && !hashmap_get2(&decls, v->name, v->name_len))
            hashmap_put2(&decls, v->name, v->name_len, v->var);
    vm->compiler.global_decl_map = decls;
}

static void input_swap_out(VirtualMachine *vm, InputSwap *s) {
    if (!s->active)
        return;
    hashmap_deinit(&vm->compiler.global_decl_map);
    vm->compiler.global_decl_map    = s->decls;
    vm->compiler.scope              = s->scope;
    vm->compiler.runtime_file_scope = s->file_scope;
}

// Parses, compiles and runs one unit. Returns 0 on success, 1 on a recoverable
// error (diagnostic printed, session state rolled back). A non-NULL `result`
// receives an expression's integer value instead of it being printed; with
// `decls_only`, an expression is an error. With `expand_macros` the text is
// more of the program's file `file`, or of its last one if that is -1.
static int repl_run_unit(VirtualMachine *vm, const char *text, bool decls_only,
                         bool expand_macros, int file, long long *result) {
    bool                entered = cccc_main_enter(vm);
    InputSwap           swap    = {0};
    input_swap_in(vm, &swap, file);
    CcExprSnapshot      snap    = cc_expr_snapshot(vm);
    // `fix` runs passes, which declare in their own input's scope.
    CcScopeMarks        inputs  = cc_input_scopes_mark(vm);
    CcPreprocessorState pp      = cc_preprocessor_save(vm);
    if (swap.active)
        hashmap_restore(&vm->compiler.macros,
                        hashmap_snapshot(&vm->compiler.input_macros[file]));
    Obj                *old_globals   = vm->compiler.globals;
    jmp_buf             jb;
    jmp_buf            *saved_jmp_buf = vm->error_jmp_buf;
    vm->error_jmp_buf                 = &jb;
    // gen_function leaves current_fn set; a unit parses at file scope. The
    // previous function's locals would otherwise be adopted (and renumbered)
    // by an expression unit's wrapper.
    Obj *saved_fn           = vm->compiler.current_fn;
    Obj *saved_locals       = vm->compiler.locals;
    vm->compiler.current_fn = NULL;
    vm->compiler.locals     = NULL;
    CcCodeMark mark         = {0};
    CcCodeMark wrapper_mark = {0};

    // What the line's comptime code changes.
    MacroFn         *old_fns           = vm->compiler.comptime.macro_fns;
    ComptimeVar     *old_vars          = vm->compiler.comptime.comptime_vars;
    int              old_pending       =
        vm->compiler.comptime_pending_includes.len;
    Obj             *old_macro_globals = vm->compiler.comptime.macro_globals;
    int              old_forwards      = vm->compiler.runtime_forwards;
    int              old_errors        = vm->error_count;
    int              old_input         = vm->compiler.comptime.cur_input;
    int old_passes[CC_PASS_KINDS];
    memcpy(old_passes, cc_tooling(vm)->num_passes, sizeof old_passes);
    volatile bool    faulted           = false;
    CcComptimeReload ctr               = {0};
    CcSyntaxMark     syntax            = cc_syntax_mark(vm);
    CcRegionCarry    regions           = cc_tooling(vm)->regions;
    HashMap         *deps              = vm->compiler.deps.dep_set;
    // `fix` text uses its file's syntax macros.
    int own_input = swap.active ? file : old_input;
    int input = expand_macros && own_input >= 0 ? own_input : CC_SESSION_INPUT;
    vm->compiler.comptime.cur_input = input;

    cc_session_comptime_begin(vm);
    if (setjmp(jb) == 0) {
        vm->compiler.pp_records_syntax = !expand_macros;
        Token *tok =
            expand_macros
                ? cc_expand_macros_only(
                      vm, tokenize_string(vm, repl_unit_name, text))
                : cc_session_preprocess(vm, repl_unit_name, text,
                                        repl_unit_line);
        vm->compiler.pp_records_syntax = false;

        // Declarations alone are compiled too, or their errors would surface
        // at whichever line next built the comptime program.
        if ((vm->compiler.comptime.macro_fns != old_fns ||
             vm->compiler.comptime.comptime_vars != old_vars ||
             (vm->compiler.comptime_pending_includes.len > old_pending &&
              !cc_tooling(vm)->no_comptime)) &&
            !cc_comptime_reload(vm, old_fns, old_vars, old_pending, &ctr, NULL,
                                tok))
            longjmp(jb, 1);

        Obj *generated = cc_session_expand_syntax(
            vm, repl_unit_name, input, &tok, cc_syntax_since(vm, &syntax));
        tok = cc_drop_emit_markers(tok);
        if (!expand_macros && cc_tooling(vm)->macro_prog &&
            cc_find_comptime_call(vm, tok, NULL)) {
            Obj *calls = cc_run_file_scope_calls(vm, repl_unit_name, &tok);
            if (calls) {
                Obj *tail = calls;
                while (tail->next)
                    tail = tail->next;
                tail->next = generated;
                generated  = calls;
            }
        }
        // The parse resolves the generated globals' extern declarations.
        vm->compiler.comptime.macro_globals = generated;

        Node        *expr_node = NULL;
        ReplUnitKind kind      = cc_parse_repl_unit(vm, tok, &expr_node);

        if (generated) {
            // The parse takes over the statics the calls named.
            generated = vm->compiler.comptime.macro_globals;
            if (generated) {
                Obj *tail = generated;
                while (tail->next)
                    tail = tail->next;
                tail->next           = vm->compiler.globals;
                vm->compiler.globals = generated;
                if (kind == REPL_UNIT_EMPTY)
                    kind = REPL_UNIT_DECL;
            }
        }
        vm->compiler.comptime.macro_globals = old_macro_globals;

        for (int i = 0; i < snap.num_uninit; i++)
            if (cc_tooling(vm)->num_passes[CC_PASS_VARIABLE] &&
                snap.uninit[i].obj->init_data)
                snap.uninit[i].obj->init_added = true;

        if (expand_macros)
            cc_pass_input_new(vm,
                              swap.active
                                  ? file
                                  : cc_tooling(vm)->input_scope_count - 1,
                              snap.globals_head);

        if (kind != REPL_UNIT_EMPTY)
            cc_session_expand_macros(
                vm, snap.globals_head,
                kind != REPL_UNIT_DECL && cc_find_comptime_call(vm, tok, NULL)
                    ? &expr_node
                    : NULL);

        // An expression runs as the body of a function, built while the
        // comptime code is still there for the passes to run on it.
        Obj *wrapper = NULL, *decls_head = vm->compiler.globals;
        if (kind == REPL_UNIT_EXPR || kind == REPL_UNIT_MIXED) {
            if (decls_only)
                error_tok(vm, tok, "expected a declaration, not an expression");
            const char *name = __builtin_gensym("__repl_eval");
            wrapper          = __builtin_ast_function(name, expr_node->ty);
            wrapper->tok     = tok;
            __builtin_ast_function_set_body(wrapper,
                                            __builtin_ast_return(expr_node));
            cc_session_expand_macros(vm, decls_head, NULL);
        }
        cc_stop_after_errors(vm, old_errors); // `fix` runs while collecting
        cc_session_comptime_end(vm);

        switch (kind) {
            case REPL_UNIT_EMPTY:
                break;

            case REPL_UNIT_DECL:
                cc_repl_compile_new_marked(vm, snap.globals_head, &mark);
                break;

            case REPL_UNIT_EXPR:
            case REPL_UNIT_MIXED: {
                // Declarations are compiled first, under their own mark, so
                // that discarding the wrapper keeps them.
                Obj        *base  = snap.globals_head;
                CcCodeMark *wmark = &mark;
                if (kind == REPL_UNIT_MIXED) {
                    Obj *head = vm->compiler.globals, *last = head;
                    while (last->next != decls_head)
                        last = last->next;
                    vm->compiler.globals = decls_head;
                    cc_repl_compile_new_marked(vm, base, &mark);
                    base                 = vm->compiler.globals;
                    wmark                = &wrapper_mark;
                    last->next           = base;
                    vm->compiler.globals = head;
                    vm->compiler.locals     = NULL;
                    vm->compiler.current_fn = NULL;
                }
                cc_repl_compile_new_marked(vm, base, wmark);
                wmark->confined =
                    cc_wrapper_is_confined(vm, wrapper, result == NULL);

                long long ival = 0;
                double    fval = 0.0;
                if (!cc_expr_exec_wrapper(vm, wrapper, &ival, &fval))
                    faulted = true;
                else if (result)
                    *result = ival;
                else
                    repl_print_result(vm, expr_node->ty, ival, fval);

                // One-shot wrapper: drop it from the persistent globals list so
                // it is not recompiled by future units.
                vm->compiler.globals = base;
                cc_code_discard(vm, wmark);
                break;
            }
        }

        vm->error_jmp_buf       = saved_jmp_buf;
        vm->compiler.current_fn = saved_fn;
        vm->compiler.locals     = saved_locals;
        cc_expr_snapshot_discard(&snap);
        cc_input_scopes_discard(&inputs);
        if (swap.active)
            cc_preprocessor_restore(vm, pp);
        else
            cc_preprocessor_discard(&pp);
        input_swap_out(vm, &swap);
        if (swap.active)
            cc_publish_new(vm, old_globals, file);
        cc_comptime_reload_commit(&ctr);
        cc_session_add_input(vm, tok);
        vm->compiler.comptime.cur_input        = old_input;
        vm->compiler.runtime_forwards = old_forwards;
        cccc_main_leave(vm, entered);
        return faulted;
    }
    vm->error_jmp_buf              = saved_jmp_buf;
    vm->compiler.current_fn        = saved_fn;
    vm->compiler.pp_records_syntax = false;
    cc_syntax_rollback(vm, &syntax);
    cc_deps_abort(vm, deps);
    cc_tooling(vm)->regions = regions;
    memcpy(cc_tooling(vm)->num_passes, old_passes, sizeof old_passes);
    repl_print_pending_error(vm);
    cc_session_comptime_end(vm);
    // Discard first: it finds the refused bodies by their code addresses.
    cc_code_discard(vm, &wrapper_mark);
    cc_code_discard(vm, &mark);
    cc_comptime_reload_rollback(vm, &ctr);
    vm->compiler.comptime.macro_fns            = old_fns;
    vm->compiler.comptime.comptime_vars        = old_vars;
    vm->compiler.comptime.macro_globals        = old_macro_globals;
    vm->compiler.runtime_forwards     = old_forwards;
    vm->compiler.comptime.cur_input            = old_input;
    vm->compiler.comptime_pending_includes.len = old_pending;
    cc_expr_snapshot_restore(vm, &snap);
    cc_input_scopes_restore(vm, &inputs);
    cc_preprocessor_restore(vm, pp);
    input_swap_out(vm, &swap);
    cccc_main_leave(vm, entered);
    return 1;
}

static void repl_process_unit(VirtualMachine *vm, const char *text) {
    repl_run_unit(vm, text, false, false, -1, NULL);
}

int cc_redefine_function(VirtualMachine *vm, const char *src) {
    return cc_redefine_in_input(vm, src, -1);
}

int cc_redefine_in_input(VirtualMachine *vm, const char *src, int input) {
    if (vm->compiler.compile_only) {
        fprintf(stderr, "error: hot reload is VM-only\n");
        return 1;
    }
    bool saved                         = vm->compiler.allow_fn_redefinition;
    vm->compiler.allow_fn_redefinition = true;
    int rc = repl_run_unit(vm, src, true, true, input, NULL);
    vm->compiler.allow_fn_redefinition = saved;
    return rc;
}

int cc_repl_eval(VirtualMachine *vm, const char *expr, long long *result) {
    return repl_run_unit(vm, expr, false, false, -1, result);
}

// ---------------------------------------------------------------------
// Session setup and main loop
// ---------------------------------------------------------------------

// Mirrors the stack-setup portion of cc_run_at (src/core/vm.c) -- reserving the
// full poolsize_max range but only committing poolsize, and recording
// initial_sp/initial_bp so repl_exec_wrapper can reset to a clean stack
// before every evaluation, exactly like execute_macro_fn does for comptime
// macro bodies.
static void repl_init_stack(VirtualMachine *vm) {
    size_t reserved_stack = (size_t)vm->poolsize_max * sizeof(long long);
    size_t initial_stack  = (size_t)vm->poolsize * sizeof(long long);
    vm->sp = (long long *)((char *)vm->stack_seg + reserved_stack);
    vm->bp = vm->sp;
    vm->stack_base =
        (long long *)((char *)vm->stack_seg + reserved_stack - initial_stack);

    vm->initial_sp = vm->sp;
    vm->initial_bp = vm->bp;
}

void cc_repl_init(VirtualMachine *vm) {
    // One-time session setup: enter the persistent global scope and declare
    // builtins by calling parse() on an empty token stream (mirrors how a
    // normal compile bootstraps global scope, but nothing is ever parsed
    // into it directly -- later units go through cc_parse_repl_unit
    // instead, which never resets vm->compiler.globals/scope).
    Token *eof_tok = tokenize_string(vm, "<repl-init>", "");
    convert_pp_tokens(vm, eof_tok);
    parse(vm, eof_tok);

    // Force segment allocation + reserve text_seg[0], same as the first
    // cc_compile() call would, then set up the VM stack once for the whole
    // session.
    cc_repl_compile_new(vm, NULL);
    repl_init_stack(vm);

    // reset getopt state once for the whole REPL session, not per
    // statement (cc_expr_exec_wrapper below runs once per input line) --
    // same "once per program run" reasoning as cc_run()'s own call.
    cccc_reset_run_state(vm);

    vm->compiler.allow_fn_redefinition = true;
    vm->compiler.comptime.cur_input             = CC_SESSION_INPUT;
    cc_tooling(vm)->repl               = true;
    cc_define(vm, "__CCCC_REPL__", "1");
}

int cc_run_repl(VirtualMachine *vm, const char *const *startup,
                int startup_count) {
    cc_repl_init(vm);
    for (int i = 0; i < startup_count; i++)
        if (repl_run_unit(vm, startup[i], false, false, -1, NULL))
            return 1;

    printf("CCCC interactive REPL. Type :help for session commands, :quit to "
           "exit.\n");

    LineSource src = {.next = repl_read_stdin_line, .ctx = NULL, .vm = vm};
    bool       interactive = CCCC_ISATTY(CCCC_FILENO(stdin));

    if (cc_watch_active()) {
        repl_watch_vm = vm;
        setvbuf(stdin, NULL, _IONBF, 0);
    }

    for (;;) {
        char *unit = repl_read_unit(&src, interactive, /*allow_commands=*/true);
        if (!unit) {
            if (interactive)
                printf("\n");
            break; // EOF
        }

        if (unit[0] == ':') {
            char  *cmd     = unit + 1;
            size_t cmd_len = strcspn(cmd, " \t");
            char  *arg     = cmd + cmd_len;

            if ((cmd_len == 4 && strncmp(cmd, "quit", 4) == 0) ||
                (cmd_len == 1 && cmd[0] == 'q')) {
                free(unit);
                break;
            } else if (cmd_len == 4 && strncmp(cmd, "help", 4) == 0) {
                repl_print_help();
            } else if (cmd_len == 4 && strncmp(cmd, "type", 4) == 0) {
                repl_cmd_type(vm, arg);
            } else if (cmd_len == 4 && strncmp(cmd, "load", 4) == 0) {
                repl_cmd_load(vm, arg);
            } else if (cmd_len == 6 && strncmp(cmd, "reload", 6) == 0) {
                repl_cmd_reload(vm, arg);
            } else {
                fprintf(stderr, "unknown command: :%.*s (try :help)\n",
                        (int)cmd_len, cmd);
            }
            free(unit);
            continue;
        }

        // Blank/whitespace-only submission: nothing to do.
        const char *p = unit;
        while (*p == ' ' || *p == '\t' || *p == '\n')
            p++;
        if (*p)
            repl_process_unit(vm, unit);
        free(unit);
    }

    // As exit() does, end without waiting for threads still running; the VM
    // cannot be torn down under them. A held GIL means one is running.
    if (!cccc_gil_try_acquire(vm))
        exit(0);
    cccc_thrd_main_reclaim(vm);
    if (cccc_thrd_any_live(vm))
        exit(0);
    cccc_gil_release(vm);
    return 0;
}
