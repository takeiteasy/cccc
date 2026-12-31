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

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include <pthread.h>
#include <strings.h> /* strncasecmp */

// The VM an embedder's cc_compile_* call is running, so a fatal error() returns
// to it instead of exiting the host.
_Thread_local VirtualMachine *cc_embed_vm;

// Reports an error and exits, or returns to the active cc_compile_* call.
void error(char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    VirtualMachine *vm = cc_embed_vm;
    if (vm && vm->error_jmp_buf) {
        char text[1024];
        vsnprintf(text, sizeof text, fmt, ap);
        va_end(ap);
        error_vm(vm, "%s", text);
    }
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

typedef struct {
    const char *name;
    uint64_t    mask;
    bool        is_group;
} WarningInfo;

static const WarningInfo warning_infos[] = {
    {"unused", CCCC_WARN_UNUSED, false},
    {"implicit-function-declaration", CCCC_WARN_IMPLICIT_FUNCTION_DECLARATION,
     false},
    {"implicit-int", CCCC_WARN_IMPLICIT_INT, false},
    {"return-type", CCCC_WARN_RETURN_TYPE, false},
    {"shadow", CCCC_WARN_SHADOW, false},
    {"format", CCCC_WARN_FORMAT, false},
    // -Wconversion is the umbrella: enables integer narrowing, sign-conversion,
    // and float-conversion.  The first entry maps the name to the full group
    // mask so -Wconversion / -Wno-conversion / -Werror=conversion all cover all
    // three sub-categories.  The second (non-group) entry exists only so that
    // cccc_warning_name(CCCC_WARN_CONVERSION) (exact-bit match) still returns
    // "conversion" for the [-Wconversion] tag in integer-narrowing diagnostics.
    {"conversion", CCCC_WARN_CONVERSION_GROUP, false},
    {"conversion", CCCC_WARN_CONVERSION, false},
    {"sign-conversion", CCCC_WARN_SIGN_CONVERSION, false},
    {"float-conversion", CCCC_WARN_FLOAT_CONVERSION, false},
    {"sign-compare", CCCC_WARN_SIGN_COMPARE, false},
    {"pointer-arith", CCCC_WARN_POINTER_ARITH, false},
    {"pedantic", CCCC_WARN_PEDANTIC, false},
    {"deprecated", CCCC_WARN_DEPRECATED, false},
    {"cpp", CCCC_WARN_CPP, false},
    {"extra-tokens", CCCC_WARN_EXTRA_TOKENS, false},
    {"large-file-embed", CCCC_WARN_LARGE_FILE_EMBED, false},
    {"cccc-macro", CCCC_WARN_CCCC_MACRO, false},
    {"comptime-block-leak", CCCC_WARN_COMPTIME_BLOCK_LEAK, false},
    {"ignored-features", CCCC_WARN_IGNORED_FEATURES, false},
    {"attributes", CCCC_WARN_ATTRIBUTES, false},
    {"user-defined-warnings", CCCC_WARN_ATTRIBUTES, false},
    {"unknown-attributes", CCCC_WARN_UNKNOWN_ATTRIBUTES, false},
    {"nodiscard", CCCC_WARN_NODISCARD, false},
    {"fallthrough", CCCC_WARN_FALLTHROUGH, false},
    {"static-array-size", CCCC_WARN_STATIC_ARRAY_SIZE, false},
    {"strict-prototypes", CCCC_WARN_STRICT_PROTOTYPES, false},
    {"discarded-qualifiers", CCCC_WARN_DISCARDED_QUALIFIERS, false},
    {"div-by-zero", CCCC_WARN_DIV_BY_ZERO, false},
    {"division-by-zero", CCCC_WARN_DIV_BY_ZERO, false},
    // Accepted, but nothing reports them.
    {"null-dereference", 0, false},
    {"restrict", 0, false},
    {"array-bounds", 0, false},
    {"stringop-overflow", 0, false},
    {"stringop-truncation", 0, false},
    {"duplicated-branches", CCCC_WARN_DUPLICATED_BRANCHES, false},
    {"duplicated-cond", CCCC_WARN_DUPLICATED_COND, false},
    {"unused-value", CCCC_WARN_UNUSED_VALUE, false},
    {"multichar", CCCC_WARN_MULTICHAR, false},
    {"main", CCCC_WARN_MAIN, false},
    {"switch-default", CCCC_WARN_SWITCH_DEFAULT, false},
    {"switch-bool", CCCC_WARN_SWITCH_BOOL, false},
    {"float-equal", CCCC_WARN_FLOAT_EQUAL, false},
    {"shift-negative-value", CCCC_WARN_SHIFT_NEGATIVE_VALUE, false},
    {"shift-overflow", CCCC_WARN_SHIFT_OVERFLOW, false},
    {"logical-op", CCCC_WARN_LOGICAL_OP, false},
    {"tautological-compare", CCCC_WARN_TAUTOLOGICAL_COMPARE, false},
    {"sizeof-pointer-memaccess", CCCC_WARN_SIZEOF_POINTER_MEMACCESS, false},
    {"switch", CCCC_WARN_SWITCH, false},
    {"switch-enum", CCCC_WARN_SWITCH_ENUM, false},
    {"enum-compare", CCCC_WARN_ENUM_COMPARE, false},
    {"old-style-definition", CCCC_WARN_OLD_STYLE_DEFINITION, false},
    {"incompatible-pointer-types", CCCC_WARN_INCOMPATIBLE_POINTER_TYPES, false},
    {"compare-distinct-pointer-types", CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES,
     false},
    {"cast-qual", CCCC_WARN_CAST_QUAL, false},
    {"cast-align", CCCC_WARN_CAST_ALIGN, false},
    {"missing-prototypes", CCCC_WARN_MISSING_PROTOTYPES, false},
    {"missing-declarations",
     CCCC_WARN_MISSING_DECLARATIONS | CCCC_WARN_EMPTY_DECLARATION, false},
    {"missing-declarations", CCCC_WARN_MISSING_DECLARATIONS, false},
    {"missing-declarations", CCCC_WARN_EMPTY_DECLARATION, false},
    {"redundant-decls", CCCC_WARN_REDUNDANT_DECLS, false},
    {"override-init", CCCC_WARN_OVERRIDE_INIT, false},
    {"unused-macros", CCCC_WARN_UNUSED_MACROS, false},
    {"nonnull", CCCC_WARN_NONNULL, false},
    {"maybe-nonnull", CCCC_WARN_MAYBE_NONNULL, false},
    {"sentinel", CCCC_WARN_SENTINEL, false},
    {"designated-init", CCCC_WARN_DESIGNATED_INIT, false},
    {"int-conversion", CCCC_WARN_INT_CONVERSION, false},
    {"native-name-collision", CCCC_WARN_NATIVE_NAME_COLLISION, false},
    {"excess-init", CCCC_WARN_EXCESS_INIT, false},
    {"auto-declarator", CCCC_WARN_AUTO_DECLARATOR, false},
    {"pointer-sign", CCCC_WARN_POINTER_SIGN, false},
    {"tentative-definition-array", CCCC_WARN_TENTATIVE_DEFINITION_ARRAY, false},
    {"all", CCCC_WARN_ALL, true},
    {"extra", CCCC_WARN_EXTRA, true},
};

const char *cccc_warning_name(CCCCWarning warning) {
    uint64_t mask = (uint64_t)warning;
    for (size_t i = 0; i < sizeof(warning_infos) / sizeof(*warning_infos); i++)
        if (!warning_infos[i].is_group && warning_infos[i].mask == mask)
            return warning_infos[i].name;
    return NULL;
}

bool cccc_warning_is_known(const char *name) {
    for (size_t i = 0; i < sizeof(warning_infos) / sizeof(*warning_infos); i++)
        if (strcmp(warning_infos[i].name, name) == 0)
            return true;
    return false;
}

uint64_t cccc_warning_mask_for_name(const char *name) {
    for (size_t i = 0; i < sizeof(warning_infos) / sizeof(*warning_infos); i++)
        if (strcmp(warning_infos[i].name, name) == 0)
            return warning_infos[i].mask;
    return 0;
}

bool cccc_warning_is_group_name(const char *name) {
    for (size_t i = 0; i < sizeof(warning_infos) / sizeof(*warning_infos); i++)
        if (strcmp(warning_infos[i].name, name) == 0)
            return warning_infos[i].is_group;
    return false;
}

void cccc_print_warning_names(FILE *out) {
    size_t n = sizeof(warning_infos) / sizeof(*warning_infos);
    for (size_t i = 0; i < n; i++) {
        bool seen = false;
        for (size_t j = 0; j < i && !seen; j++)
            seen = !strcmp(warning_infos[j].name, warning_infos[i].name);
        if (!seen)
            fprintf(out, "%s%s\n", warning_infos[i].name,
                    warning_infos[i].is_group ? "\tgroup" : "");
    }
}

// Reports a diagnostic message in the following format.
//
// foo.c:10: x = y + 1;
static void print_escaped_string_fp(FILE *f, const char *s) {
    for (; *s; s++) {
        switch (*s) {
            case '"':
                fputs("\\\"", f);
                break;
            case '\\':
                fputs("\\\\", f);
                break;
            case '\n':
                fputs("\\n", f);
                break;
            case '\r':
                fputs("\\r", f);
                break;
            case '\t':
                fputs("\\t", f);
                break;
            default:
                if ((unsigned char)*s < 0x20)
                    fprintf(f, "\\u%04x", (unsigned char)*s);
                else
                    fputc(*s, f);
        }
    }
}

// Forward decls: tok_col_no are defined below (after
// vdiagnostic_at, which historically came first in this file) but the
// expansion-note formatters need them.
static int tok_col_no(Token *tok);

// comptime expansion backtrace ("note: in expansion of..." chain).
// Capped so a recursion-limit blowup (default depth 256) doesn't print
// hundreds of note lines; the remainder is summarized in one line instead.
#define EXPANSION_NOTE_DEPTH_CAP 8

// Which chain a diagnostic at `tok` should walk: the origin stamped on the
// token itself (it survived past the end of the expansion that produced
// it) takes priority; the live expansion stack is the fallback, for an
// error raised *while* comptime code is still executing. tok may be NULL
// (error_at/warn_at report by raw source location, not by token).
static ExpansionFrame *comptime_chain(VirtualMachine *vm, Token *tok) {
    if (tok && tok_rare(tok)->expansion)
        return tok_rare(tok)->expansion;
    return vm ? vm->compiler.comptime.expansion_stack : NULL;
}

// The token's own spelling, mapped back to the source for a pasted token or a
// number made up in an `#if`.
static Token *spelling_site(Token *tok) {
    while (tok && tok_rare(tok)->src_site)
        tok = tok_rare(tok)->src_site;
    return tok;
}

// The invocation a macro body token was expanded from. A token the user wrote
// as a macro argument, or that comptime made, is spelled where it is reported.
static Token *macro_parent(Token *tok) {
    if (!tok->origin || tok->from_arg || tok_rare(tok)->expansion ||
        tok_rare(tok)->src_site)
        return NULL;
    // A comptime copy of a token links to the token it was copied from, which
    // is spelled in the same place and is no invocation.
    Token *parent = tok->origin;
    while (parent && parent->loc == tok->loc && parent->file == tok->file)
        parent = parent->origin;
    return parent;
}

// The token a diagnostic reports its location at: a macro body token is
// reported at the outermost invocation in user code.
static Token *diag_site(Token *tok) {
    Token *site = spelling_site(tok);
    while (site && macro_parent(site))
        site = spelling_site(macro_parent(site));
    return site;
}

Token *cc_diag_site_tok(Token *tok) {
    return diag_site(tok);
}

// A frame's call token, mapped back to the source for a rewritten attribute.
static Token *frame_site(ExpansionFrame *fr) {
    return fr->call_tok ? spelling_site(fr->call_tok) : NULL;
}

// One frame per macro expansion `tok` came out of, innermost first, ahead of
// the comptime frames.
static ExpansionFrame *resolve_expansion_chain(VirtualMachine *vm, Token *tok) {
    ExpansionFrame *chain = comptime_chain(vm, tok);
    if (!vm || !tok)
        return chain;
    ExpansionFrame *head = NULL, *tail = NULL;
    for (Token *t = spelling_site(tok); t && macro_parent(t);
         t        = macro_parent(t)) {
        Token          *macro = macro_parent(t);
        ExpansionFrame *fr =
            arena_alloc(&vm->compiler.parser_arena, sizeof(ExpansionFrame));
        memset(fr, 0, sizeof(ExpansionFrame));
        fr->kind     = EXPANSION_MACRO_BODY;
        fr->name     = arena_format(vm, "%.*s", macro->len, macro->loc);
        fr->call_tok = t;
        if (tail)
            tail->parent = fr;
        else
            head = fr;
        tail = fr;
    }
    if (!head)
        return chain;
    tail->parent = chain;
    return head;
}

// File name a diagnostic reports: the name a `#line` directive gave this token,
// else the real file.
// The `#line` that covers a token it is not applied to yet, or NULL.
static const LineMarker *line_marker(const Token *tok) {
    if (tok->line_final || !tok->file)
        return NULL;
    const LineMarker *m = tok->file->markers;
    while (m && m->line_no >= tok->line_no)
        m = m->prev;
    return m;
}

const char *cc_tok_file(Token *tok) {
    const LineMarker *m = line_marker(tok);
    if (m)
        return m->name;
    if (tok->filename)
        return tok->filename;
    return tok->file ? tok->file->name : NULL;
}

// One frame's note text, no "note: " prefix or trailing newline -- callers
// add those per output mode (plain text vs. JSON).
static char *format_expansion_frame(VirtualMachine *vm, ExpansionFrame *fr) {
    Token      *site    = frame_site(fr);
    int         line_no = site ? cc_tok_line(site) : 0;
    int         col_no  = site ? tok_col_no(site) : 0;
    const char *fname = site && cc_tok_file(site) ? cc_tok_file(site) : "?";
    const char *name = fr->name ? fr->name : "?";
    switch (fr->kind) {
        case EXPANSION_ATTR_HANDLER:
            // A region handler's key holds the names its library declared.
            if (!strncmp(name, "region ", 7))
                name = arena_format(vm, "region %.*s",
                                    (int)strcspn(name + 7, " "), name + 7);
            if (fr->target_desc)
                return arena_format(vm,
                                    "while handling attribute '%s' on '%s' "
                                    "at %s:%d:%d",
                                    name, fr->target_desc, fname, line_no,
                                    col_no);
            return arena_format(vm, "while handling attribute '%s' at %s:%d:%d",
                                name, fname, line_no, col_no);
        case EXPANSION_FILE_SCOPE:
            return arena_format(vm,
                                "in file-scope generation by '%s' at %s:%d:%d",
                                name, fname, line_no, col_no);
        case EXPANSION_SYNTAX_MACRO:
        case EXPANSION_SYNTAX_CASE: {
            Token      *def  = fr->target_tok;
            const char *file = cc_tok_file(def) ? cc_tok_file(def) : "?";
            if (fr->kind == EXPANSION_SYNTAX_CASE)
                return arena_format(vm,
                                    "case of syntax macro '%s' defined at "
                                    "%s:%d:%d",
                                    name, file, cc_tok_line(def),
                                    tok_col_no(def));
            return arena_format(vm,
                                "in expansion of syntax macro '%s' at "
                                "%s:%d:%d (defined at %s:%d)",
                                name, fname, line_no, col_no, file,
                                cc_tok_line(def));
        }
        case EXPANSION_PRAGMA:
            return arena_format(vm, "in expansion of '#pragma %s' at %s:%d:%d",
                                name, fname, line_no, col_no);
        case EXPANSION_READER:
            return arena_format(vm,
                                "in reader '%s' at %s:%d:%d (defined at "
                                "%s:%d)",
                                name, fname, line_no, col_no,
                                cc_tok_file(fr->target_tok)
                                    ? cc_tok_file(fr->target_tok)
                                    : "?",
                                cc_tok_line(fr->target_tok));
        case EXPANSION_DEFINITION:
            return arena_format(vm, "'%s' is defined at %s:%d:%d", name, fname,
                                line_no, col_no);
        case EXPANSION_NOTE:
            return arena_format(vm, "%s at %s:%d:%d", name, fname, line_no,
                                col_no);
        case EXPANSION_MACRO_BODY:
            return arena_format(vm, "expanded from macro '%s' at %s:%d:%d",
                                name, fname, line_no, col_no);
        case EXPANSION_MACRO_CALL:
        default:
            return arena_format(vm, "in expansion of macro '%s' at %s:%d:%d",
                                name, fname, line_no, col_no);
    }
}

// `fr`, or the first frame around it that is not an attribute a library writes
// for itself.
static ExpansionFrame *shown_frame(ExpansionFrame *fr) {
    while (fr && fr->kind == EXPANSION_ATTR_HANDLER && fr->name &&
           !strncmp(fr->name, "__", 2))
        fr = fr->parent;
    return fr;
}

// Direct-mode (unbuffered stderr) note printing, capped at
// EXPANSION_NOTE_DEPTH_CAP with a "... N more" summary line.
static void print_expansion_notes(FILE *f, VirtualMachine *vm,
                                  ExpansionFrame *chain) {
    int total = 0;
    for (ExpansionFrame *fr = shown_frame(chain); fr; fr = shown_frame(fr->parent))
        total++;
    int i = 0;
    for (ExpansionFrame *fr = shown_frame(chain); fr && i < EXPANSION_NOTE_DEPTH_CAP;
         fr = shown_frame(fr->parent), i++)
        fprintf(f, "  note: %s\n", format_expansion_frame(vm, fr));
    if (total > EXPANSION_NOTE_DEPTH_CAP) {
        int rest = total - EXPANSION_NOTE_DEPTH_CAP;
        fprintf(f, "  note: ... %d more expansion frame%s\n", rest,
                rest == 1 ? "" : "s");
    }
}

// Buffered-mode note collection: one CompileError node (severity 2) per
// frame, capped the same way as print_expansion_notes. Attached to
// CompileError.notes by the collect blocks in error_at/error_tok/
// error_tok_recover/warn_tok, and printed verbatim by cc_print_all_errors.
static CompileError *build_expansion_notes(VirtualMachine *vm,
                                           ExpansionFrame *chain) {
    if (!vm || !chain)
        return NULL;
    int total = 0;
    for (ExpansionFrame *fr = shown_frame(chain); fr; fr = shown_frame(fr->parent))
        total++;
    CompileError *head = NULL, *tail = NULL;
    int           i = 0;
    for (ExpansionFrame *fr = shown_frame(chain); fr && i < EXPANSION_NOTE_DEPTH_CAP;
         fr = shown_frame(fr->parent), i++) {
        CompileError *note =
            arena_alloc(&vm->compiler.parser_arena, sizeof(CompileError));
        memset(note, 0, sizeof(CompileError));
        note->message =
            arena_format(vm, "  note: %s\n", format_expansion_frame(vm, fr));
        Token *site    = frame_site(fr);
        note->filename = site ? cc_tok_file(site) : NULL;
        note->line_no  = site ? cc_tok_line(site) : 0;
        note->col_no   = site ? tok_col_no(site) : 0;
        note->severity = 2; // note
        if (!head)
            head = tail = note;
        else {
            tail->next = note;
            tail       = note;
        }
    }
    if (total > EXPANSION_NOTE_DEPTH_CAP) {
        int           rest = total - EXPANSION_NOTE_DEPTH_CAP;
        CompileError *note =
            arena_alloc(&vm->compiler.parser_arena, sizeof(CompileError));
        memset(note, 0, sizeof(CompileError));
        note->message  = arena_format(vm,
                                      "  note: ... %d more expansion "
                                      "frame%s\n",
                                      rest, rest == 1 ? "" : "s");
        note->severity = 2;
        if (!head)
            head = tail = note;
        else {
            tail->next = note;
            tail       = note;
        }
    }
    return head;
}

// A source line longer than this is shown as a window around the error, so a
// minified line cannot push the caret and message out of the report.
#define DIAG_LINE_MAX 256
#define DIAG_LINE_WINDOW 120

typedef struct {
    char *from, *to;
    bool  head, tail; // Text was cut before `from` / after `to`
} LineView;

static LineView line_view(char *line, char *end, char *loc) {
    LineView v = {line, end, false, false};
    if (end - line <= DIAG_LINE_MAX)
        return v;
    if (loc - line > DIAG_LINE_WINDOW) {
        v.from = loc - DIAG_LINE_WINDOW;
        while (v.from > line && (*v.from & 0xC0) == 0x80)
            v.from--;
        v.head = true;
    }
    if (end - loc > DIAG_LINE_WINDOW) {
        v.to = loc + DIAG_LINE_WINDOW;
        while (v.to < end && (*v.to & 0xC0) == 0x80)
            v.to++;
        v.tail = true;
    }
    return v;
}

// Caret padding for `loc` under the line as `v` shows it.
static void view_caret_padding(VirtualMachine *vm, LineView v, char *loc,
                               char *pad, int cap) {
    int n = v.head ? snprintf(pad, cap, "...") : 0;
    // The "..." takes three columns the caret must skip.
    if (v.head)
        memset(pad, ' ', n);
    caret_padding(vm, v.from, (int)(loc - v.from), pad + n, cap - n);
}

bool cc_print_warning(VirtualMachine *vm, const char *text) {
    HashMap *shown = &vm->compiler.shown_warnings;
    intptr_t left  = (intptr_t)hashmap_get(shown, text);
    if (left > 0) {
        hashmap_put(shown, text, (void *)(left - 1));
        return false;
    }
    fputs(text, stderr);
    if (vm->compiler.warning_record)
        fwrite(text, 1, strlen(text) + 1, vm->compiler.warning_record);
    return true;
}

//               ^ error: <message here>
static void vdiagnostic_at(VirtualMachine *vm, const char *filename, char *input,
                           int line_no, char *loc, const char *kind,
                           const char *warn_name, ExpansionFrame *chain,
                           char *fmt, va_list ap) {
    // Guard: loc must be within the file's contents buffer.
    // Synthesized tokens (e.g. incremental $@k placeholders) may have their
    // loc rewritten to arena memory; clamp to input start so display_width
    // does not scan out-of-bounds arena bytes.
    char *file_end = input + strlen(input);
    if (loc < input || loc > file_end)
        loc = input;

    // Find a line containing `loc`.
    char *line = loc;
    while (input < line && line[-1] != '\n')
        line--;

    char *end = loc;
    while (*end && *end != '\n')
        end++;

    int col_no = (int)(loc - line) + 1;

    // JSON diagnostic mode: emit one JSON object per diagnostic, no buffering.
    if (vm && vm->compiler.diagnostic_json) {
        char    plain_msg[4096];
        va_list ap2;
        va_copy(ap2, ap);
        vsnprintf(plain_msg, sizeof(plain_msg), fmt, ap2);
        va_end(ap2);
        char  *json = NULL;
        size_t size = 0;
        FILE  *out  = open_memstream(&json, &size);
        fprintf(out, "{\"severity\":\"%s\",\"file\":\"", kind);
        print_escaped_string_fp(out, filename);
        fprintf(out, "\",\"line\":%d,\"column\":%d,\"message\":\"", line_no,
                col_no);
        print_escaped_string_fp(out, plain_msg);
        if (warn_name)
            fprintf(out, "\",\"option\":\"-W%s\"", warn_name);
        else
            fprintf(out, "\",\"option\":null");
        if (chain) {
            fprintf(out, ",\"notes\":[");
            int total = 0;
            for (ExpansionFrame *fr = shown_frame(chain); fr; fr = shown_frame(fr->parent))
                total++;
            int i = 0;
            for (ExpansionFrame *fr = shown_frame(chain); fr && i < EXPANSION_NOTE_DEPTH_CAP;
                 fr = shown_frame(fr->parent), i++) {
                if (i)
                    fprintf(out, ",");
                char  *note_msg = format_expansion_frame(vm, fr);
                Token *site     = frame_site(fr);
                fprintf(out, "{\"file\":\"");
                print_escaped_string_fp(out, site && cc_tok_file(site)
                                                    ? cc_tok_file(site)
                                                    : "?");
                fprintf(out, "\",\"line\":%d,\"column\":%d,\"message\":\"",
                        site ? cc_tok_line(site) : 0,
                        site ? tok_col_no(site) : 0);
                print_escaped_string_fp(out, note_msg);
                fprintf(out, "\"}");
            }
            fprintf(out, "]");
            if (total > EXPANSION_NOTE_DEPTH_CAP)
                fprintf(out, ",\"notes_truncated\":%d",
                        total - EXPANSION_NOTE_DEPTH_CAP);
        }
        fprintf(out, "}\n");
        fclose(out);
        if (strcmp(kind, "warning") == 0)
            cc_print_warning(vm, json);
        else
            fputs(json, stderr);
        free(json);
        vm->error_message = NULL;
        return;
    }

    // If error handling or error collection is enabled, save error to buffer
    if (vm && (vm->error_jmp_buf || vm->collect_errors)) {
        // Build error message into a buffer
        char *msg = arena_alloc(&vm->compiler.parser_arena,
                                4096); // Allocate space for error message
        if (!msg) {
            fprintf(stderr, "Failed to allocate error message buffer\n");
            exit(1);
        }
        memset(msg, 0, 4096);

        LineView view = line_view(line, end, loc);
        // Format the diagnostic message
        int pos = snprintf(msg, 4096, "%s:%d: ", filename, line_no);
        if (pos > 4096)
            pos = 4096;
        pos += snprintf(msg + pos, 4096 - pos, "%s%.*s%s\n",
                        view.head ? "..." : "", (int)(view.to - view.from),
                        view.from, view.tail ? "..." : "");
        if (pos > 4096)
            pos = 4096;

        int indent     = strlen(filename) + snprintf(NULL, 0, ":%d: ", line_no);
        char pad[1024];
        view_caret_padding(vm, view, loc, pad, sizeof(pad));
        pos += snprintf(msg + pos, 4096 - pos, "%*s%s^ %s: ", indent, "", pad,
                        kind);

        va_list ap_copy;
        va_copy(ap_copy, ap);
        int written = vsnprintf(msg + pos, 4096 - pos, fmt, ap_copy);
        va_end(ap_copy);
        int text_len = written > 4096 - pos - 1 ? 4096 - pos - 1 : written;
        vm->error_text =
            arena_strndup(vm, msg + pos, text_len > 0 ? text_len : 0);
        if (written > 0) {
            pos += written;
            if (pos > 4096)
                pos = 4096;
        }
        if (warn_name && pos < 4096) {
            int suffix = snprintf(msg + pos, 4096 - pos, " [-W%s]", warn_name);
            if (suffix > 0) {
                pos += suffix;
                if (pos > 4096)
                    pos = 4096;
            }
        }
        if (pos < 4096)
            snprintf(msg + pos, 4096 - pos, "\n");

        vm->error_message = msg;
        vm->pending_notes = build_expansion_notes(vm, chain);
        return; // Don't print to stderr or exit
    }

    // Normal mode: print to stderr
    LineView view   = line_view(line, end, loc);
    int      indent = fprintf(stderr, "%s:%d: ", filename, line_no);
    fprintf(stderr, "%s%.*s%s\n", view.head ? "..." : "",
            (int)(view.to - view.from), view.from, view.tail ? "..." : "");

    // Show the error message.
    char pad[1024];
    view_caret_padding(vm, view, loc, pad, sizeof(pad));
    fprintf(stderr, "%*s%s^ %s: ", indent, "", pad, kind);
    vfprintf(stderr, fmt, ap);
    if (warn_name)
        fprintf(stderr, " [-W%s]", warn_name);
    fprintf(stderr, "\n");
    if (chain)
        print_expansion_notes(stderr, vm, chain);
}

// Frames of a guest callback the error interrupted are abandoned.
static _Noreturn void jump_to_error_handler(VirtualMachine *vm) {
    if (!vm->error_recovers)
        cccc_callback_chains_abandon();
    longjmp(*vm->error_jmp_buf, 1);
}

static void verror_at(VirtualMachine *vm, const char *filename, char *input,
                      int line_no, char *loc, ExpansionFrame *chain, char *fmt,
                      va_list ap) {
    vdiagnostic_at(vm, filename, input, line_no, loc, "error", NULL, chain, fmt,
                   ap);
}

// The end of preprocessing: `#line` becomes part of the token's position.
void cc_finalize_line(Token *tok) {
    if (tok->line_final)
        return;
    tok->line_no    += tok->line_delta;
    tok->line_final  = true;
}

// Compute line number from a token's location if it hasn't been set yet.
// This handles tokens created before add_line_numbers() runs (e.g. errors
// during tokenize()).
int cc_tok_line(Token *tok) {
    if (tok->line_no > 0) {
        const LineMarker *m = line_marker(tok);
        return tok->line_no + (m ? m->delta : 0);
    }
    if (!tok->file || !tok->file->contents || !tok->loc)
        return 0;
    int line_no = tok->file->first_line;
    for (char *p = tok->file->contents; p < tok->loc; p++)
        if (*p == '\n')
            line_no++;
    return line_no;
}

static int tok_col_no(Token *tok) {
    if (tok->col_no > 0)
        return tok->col_no;
    if (!tok->file || !tok->file->contents || !tok->loc)
        return 0;
    char *line_start = tok->loc;
    while (line_start > tok->file->contents && line_start[-1] != '\n')
        line_start--;
    return (int)(tok->loc - line_start) + 1;
}

// Wraps vm->error_message (+ vm->error_text, vm->pending_notes) in a
// CompileError and appends it to vm->errors. Returns the new node, or NULL if
// there is no message. Consumes and clears all three. Severity 1 is counted as
// a warning, anything else as an error.
static CompileError *collect_diagnostic(VirtualMachine *vm,
                                        const char *filename, int line_no,
                                        int col_no, int severity,
                                        const char *warn_name) {
    if (!(vm && vm->error_message))
        return NULL;
    CompileError *err =
        arena_alloc(&vm->compiler.parser_arena, sizeof(CompileError));
    err->message   = vm->error_message;
    err->text      = vm->error_text;
    err->filename  = filename;
    err->line_no   = line_no;
    err->col_no    = col_no;
    err->severity  = severity;
    err->warn_name = warn_name;
    err->next      = NULL;
    err->notes     = vm->pending_notes;

    if (!vm->errors) {
        vm->errors = vm->errors_tail = err;
    } else {
        vm->errors_tail->next = err;
        vm->errors_tail       = err;
    }
    if (severity == 1)
        vm->warning_count++;
    else
        vm->error_count++;
    vm->error_message = NULL; // Clear so it's not reused
    vm->error_text    = NULL;
    vm->pending_notes = NULL;
    return err;
}

static CompileError *collect_compile_error(VirtualMachine *vm,
                                           const char *filename, int line_no,
                                           int col_no) {
    if (!(vm && vm->collect_errors))
        return NULL;
    return collect_diagnostic(vm, filename, line_no, col_no, 0, NULL);
}

void error_at(VirtualMachine *vm, char *loc, char *fmt, ...) {
    int line_no = vm->compiler.current_file->first_line;
    for (char *p = vm->compiler.current_file->contents; p < loc; p++)
        if (*p == '\n')
            line_no++;

    // Calculate column number
    int   col_no     = 1;
    char *line_start = loc;
    while (line_start > vm->compiler.current_file->contents &&
           line_start[-1] != '\n') {
        line_start--;
        col_no++;
    }

    ExpansionFrame *chain = resolve_expansion_chain(vm, NULL);
    va_list         ap;
    va_start(ap, fmt);
    verror_at(vm, vm->compiler.current_file->name,
              vm->compiler.current_file->contents, line_no, loc, chain, fmt,
              ap);
    va_end(ap);

    collect_compile_error(vm, vm->compiler.current_file->name, line_no, col_no);

    // Always use longjmp/exit (Level 1: no parser recovery)
    if (vm && vm->error_jmp_buf) {
        jump_to_error_handler(vm);
    }
    exit(1);
}

void error_tok(VirtualMachine *vm, Token *tok, char *fmt, ...) {
    Token          *site    = diag_site(tok);
    int             line_no = cc_tok_line(site);
    int             col_no  = tok_col_no(site);

    ExpansionFrame *chain   = resolve_expansion_chain(vm, tok);
    va_list         ap;
    va_start(ap, fmt);
    verror_at(vm, cc_tok_file(site), site->file->contents, line_no, site->loc,
              chain, fmt, ap);
    va_end(ap);

    collect_compile_error(vm, cc_tok_file(site), line_no, col_no);

    // Always use longjmp/exit (Level 1: no parser recovery)
    if (vm && vm->error_jmp_buf) {
        jump_to_error_handler(vm);
    }
    exit(1);
}

// An error with no source location.
void error_vm(VirtualMachine *vm, char *fmt, ...) {
    char    text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    if (vm && vm->compiler.diagnostic_json) {
        fprintf(stderr, "{\"severity\":\"error\",\"file\":null,\"message\":\"");
        print_escaped_string_fp(stderr, text);
        fprintf(stderr, "\",\"option\":null}\n");
    } else if (vm && (vm->error_jmp_buf || vm->collect_errors)) {
        vm->error_message = arena_format(vm, "error: %s\n", text);
        vm->error_text    = arena_strndup(vm, text, strlen(text));
        collect_compile_error(vm, NULL, 0, 0);
    } else {
        fprintf(stderr, "error: %s\n", text);
    }
    if (vm && vm->error_jmp_buf)
        jump_to_error_handler(vm);
    exit(1);
}

// Error reporting with recovery support (Level 2)
// Returns true if parsing should continue with recovery, false if max errors
// hit
bool error_tok_recover(VirtualMachine *vm, Token *tok, char *fmt, ...) {
    Token          *site    = diag_site(tok);
    int             line_no = cc_tok_line(site);
    int             col_no  = tok_col_no(site);

    ExpansionFrame *chain   = resolve_expansion_chain(vm, tok);
    va_list         ap;
    va_start(ap, fmt);
    verror_at(vm, cc_tok_file(site), site->file->contents, line_no, site->loc,
              chain, fmt, ap);
    va_end(ap);

    if (collect_compile_error(vm, cc_tok_file(site), line_no, col_no)) {
        // Check if we've hit max errors
        if (vm->max_errors > 0 && vm->error_count >= vm->max_errors) {
            // Too many errors, bail out
            if (vm->error_jmp_buf) {
                jump_to_error_handler(vm);
            }
            return false;
        }

        return true; // Continue with recovery
    }

    // If error collection not enabled, use old behavior
    if (vm && vm->error_jmp_buf) {
        jump_to_error_handler(vm);
    }
    exit(1);
}

void cc_stop_after_errors(VirtualMachine *vm, int before) {
    if (vm->error_count == before)
        return;
    if (vm->error_jmp_buf)
        jump_to_error_handler(vm);
    exit(1);
}

void warn_tok(VirtualMachine *vm, Token *tok, CCCCWarning category, char *fmt,
              ...) {
    uint64_t mask = (uint64_t)category;

    // Use per-token effective state if the preprocessor stamped it; otherwise
    // fall back to the global compiler warning state.
    bool     stamped      = tok && tok_state(tok)->diag_stamped;
    uint64_t eff_warnings = stamped ? tok_state(tok)->diag_warnings
                            : vm    ? vm->compiler.warnings
                                    : 0;
    uint64_t eff_werror   = stamped ? tok_state(tok)->diag_werror
                            : vm    ? vm->compiler.warning_errors
                                    : 0;

    if (!vm || vm->compiler.comptime.quiet_splice || !(eff_warnings & mask))
        return;

    Token      *site      = diag_site(tok);

    // cccc's own headers are quiet. An extension one of their macros spells is
    // theirs too; other warnings may point at a `NULL` the user passed.
    Token *theirs =
        category == CCCC_WARN_PEDANTIC ? spelling_site(tok) : site;
    if (theirs && theirs->file &&
        cc_file_is_own_header(vm, theirs->file->name))
        return;

    int         line_no   = cc_tok_line(site);
    int         col_no    = tok_col_no(site);

    const char *warn_name = cccc_warning_name(category);
    bool        is_error =
        (vm->warnings_as_errors && !(vm->compiler.warning_no_errors & mask)) ||
        (eff_werror & mask);

    ExpansionFrame *chain = resolve_expansion_chain(vm, tok);
    va_list         ap;
    va_start(ap, fmt);
    vdiagnostic_at(vm, cc_tok_file(site), site->file->contents, line_no,
                   site->loc, is_error ? "error" : "warning", warn_name, chain,
                   fmt, ap);
    va_end(ap);

    // If error_jmp_buf is set but collect_errors is false, print the warning
    // now (verror_at will have stored it in error_message without printing)
    if (vm->error_jmp_buf && !vm->collect_errors && !is_error &&
        vm->error_message) {
        cc_print_warning(vm, vm->error_message);
        vm->error_message = NULL;
        vm->pending_notes = NULL;
    }

    // If this warning is treated as an error, collect it as an error and abort.
    if (is_error) {
        if (vm->collect_errors)
            collect_diagnostic(vm, cc_tok_file(site), line_no, col_no, 0,
                               warn_name);

        // Use longjmp like error_tok
        if (vm->error_jmp_buf) {
            jump_to_error_handler(vm);
        }
        exit(1);
    }

    // Collect warning if error collection is enabled
    if (vm->collect_errors)
        collect_diagnostic(vm, cc_tok_file(site), line_no, col_no, 1,
                           warn_name);
}

void warn_at(VirtualMachine *vm, char *loc, CCCCWarning category, char *fmt,
             ...) {
    uint64_t mask = (uint64_t)category;

    if (!vm || !(vm->compiler.warnings & mask))
        return;

    int line_no = vm->compiler.current_file->first_line;
    for (char *p = vm->compiler.current_file->contents; p < loc; p++)
        if (*p == '\n')
            line_no++;

    int   col_no     = 1;
    char *line_start = loc;
    while (line_start > vm->compiler.current_file->contents &&
           line_start[-1] != '\n') {
        line_start--;
        col_no++;
    }

    const char *warn_name = cccc_warning_name(category);
    bool        is_error =
        (vm->warnings_as_errors && !(vm->compiler.warning_no_errors & mask)) ||
        (vm->compiler.warning_errors & mask);

    va_list ap;
    va_start(ap, fmt);
    vdiagnostic_at(vm, vm->compiler.current_file->name,
                   vm->compiler.current_file->contents, line_no, loc,
                   is_error ? "error" : "warning", warn_name,
                   resolve_expansion_chain(vm, NULL), fmt, ap);
    va_end(ap);

    if (vm->error_jmp_buf && !vm->collect_errors && !is_error &&
        vm->error_message) {
        cc_print_warning(vm, vm->error_message);
        vm->error_message = NULL;
    }

    const char *file = vm->compiler.current_file->name;
    if (is_error) {
        if (vm->collect_errors)
            collect_diagnostic(vm, file, line_no, col_no, 0, warn_name);
        if (vm->error_jmp_buf)
            jump_to_error_handler(vm);
        exit(1);
    }

    if (vm->collect_errors)
        collect_diagnostic(vm, file, line_no, col_no, 1, warn_name);
}

// Returns the canonical single/double-char spelling for a C digraph, or NULL.
// Digraphs (C23 §6.4.6): %:%:→## <:→[ :>→] <%→{ %>→} %:→#
static const char *digraph_canonical(char *loc, int len) {
    if (len == 4 && memcmp(loc, "%:%:", 4) == 0)
        return "##";
    if (len == 2) {
        if (memcmp(loc, "<:", 2) == 0)
            return "[";
        if (memcmp(loc, ":>", 2) == 0)
            return "]";
        if (memcmp(loc, "<%", 2) == 0)
            return "{";
        if (memcmp(loc, "%>", 2) == 0)
            return "}";
        if (memcmp(loc, "%:", 2) == 0)
            return "#";
    }
    return NULL;
}

// True when two token lists spell the same text, ignoring where they sit.
bool cc_tokens_same(const Token *a, const Token *b) {
    for (; a && b; a = a->next, b = b->next) {
        if (a->kind != b->kind || a->len != b->len ||
            memcmp(a->loc, b->loc, (size_t)a->len))
            return false;
        if (a->kind == TK_EOF)
            return true;
    }
    return false;
}

// Consumes the current token if it matches `op`.
bool equal(Token *tok, const char *op) {
    if (!tok)
        return false;
    char c = tok->len ? tok->loc[0] : '\0';
    if (c == '<' || c == '%' || c == ':') {
        const char *canon = digraph_canonical(tok->loc, tok->len);
        if (canon)
            return strcmp(canon, op) == 0;
    }
    for (int i = 0; i < tok->len; i++)
        if (!op[i] || tok->loc[i] != op[i])
            return false;
    return op[tok->len] == '\0';
}

// Ensure that the current token is `op`.
Token *skip(VirtualMachine *vm, Token *tok, char *op) {
    if (!tok) {
        if (vm && vm->error_jmp_buf) {
            fprintf(stderr, "expected '%s'\n", op);
            jump_to_error_handler(vm);
        }
        error("expected '%s'", op);
    }
    if (!equal(tok, op))
        error_tok(vm, tok, "expected '%s'", op);
    return tok->next;
}

bool consume(VirtualMachine *vm, Token **rest, Token *tok, char *str) {
    if (!tok) {
        *rest = NULL;
        return false;
    }
    if (equal(tok, str)) {
        *rest = tok->next;
        return true;
    }
    *rest = tok;
    return false;
}

// Allocators for a token's lazily created cold-field groups.
#define TOK_GROUP_MUT(fn, field, T)                                            \
    T *fn(VirtualMachine *vm, Token *t) {                                      \
        if (!t->field) {                                                       \
            t->field = arena_alloc(&vm->compiler.parser_arena, sizeof(T));     \
            memset(t->field, 0, sizeof(T));                                    \
        }                                                                      \
        return t->field;                                                       \
    }
TOK_GROUP_MUT(tok_lit_mut, lit, TokenLit)
TOK_GROUP_MUT(tok_rare_mut, rare, TokenRare)
#undef TOK_GROUP_MUT

// Copies *src over *dst, giving dst its own copy of every mutable group.
void token_assign(VirtualMachine *vm, Token *dst, const Token *src) {
    *dst = *src;
    if (src->lit) {
        dst->lit  = NULL;
        *tok_lit_mut(vm, dst) = *src->lit;
    }
    if (src->rare) {
        dst->rare = NULL;
        *tok_rare_mut(vm, dst) = *src->rare;
    }
}

// Stamps tok with the current diagnostic and pack state, sharing one
// TokenState across the run of tokens that see the same state.
void cc_stamp_token_state(VirtualMachine *vm, Token *tok) {
    uint64_t          warnings = vm->compiler.warnings;
    uint64_t          werror   = vm->compiler.warning_errors;
    const TokenState *cur      = vm->compiler.token_state_cur;
    const CcRegion   *regions  = tok_state(tok)->regions;
    if (!cur || cur->regions != regions || cur->diag_warnings != warnings || cur->diag_werror != werror ||
        cur->pack_align != vm->compiler.pack_cur ||
        cur->visibility != vm->compiler.visibility_cur ||
        cur->gcc_opts != vm->compiler.gcc_opts_cur ||
        cur->stdc != vm->compiler.stdc_cur ||
        cur->pragmas != vm->compiler.pending_pragmas) {
        TokenState *fresh =
            arena_alloc(&vm->compiler.parser_arena, sizeof(TokenState));
        fresh->diag_warnings         = warnings;
        fresh->diag_werror           = werror;
        fresh->diag_stamped          = true;
        fresh->pack_align            = vm->compiler.pack_cur;
        fresh->visibility            = vm->compiler.visibility_cur;
        fresh->gcc_opts              = vm->compiler.gcc_opts_cur;
        fresh->stdc                  = vm->compiler.stdc_cur;
        fresh->pragmas               = vm->compiler.pending_pragmas;
        fresh->regions               = regions;
        cur                          = fresh;
        vm->compiler.token_state_cur = cur;
    }
    tok->state = cur;
    // A body pragma belongs to the one token after it.
    vm->compiler.pending_pragmas = NULL;
}

Token *cc_token_alloc(VirtualMachine *vm) {
    Token *tok = vm->compiler.token_free;
    if (tok)
        vm->compiler.token_free = tok->next;
    else
        tok = arena_alloc(&vm->compiler.parser_arena, sizeof(Token));
    memset(tok, 0, sizeof(Token));
    return tok;
}

// Recycles the chain first..last (inclusive). Nothing may point into it.
void cc_token_release(VirtualMachine *vm, Token *first, Token *last) {
    last->next              = vm->compiler.token_free;
    vm->compiler.token_free = first;
}

static Token *new_token(VirtualMachine *vm, TokenKind kind, char *start,
                        char *end) {
    Token *tok          = cc_token_alloc(vm);
    tok->kind           = kind;
    tok->loc            = start;
    tok->len            = end - start;
    tok->file           = vm->compiler.current_file;
    tok->filename       = vm->compiler.current_file->display_name;
    tok->at_bol         = vm->compiler.at_bol;
    tok->has_space      = vm->compiler.has_space;

    vm->compiler.at_bol = vm->compiler.has_space = false;
    return tok;
}

static bool startswith(VirtualMachine *vm, char *p, char *q) {
    return strncmp(p, q, strlen(q)) == 0;
}

// Read an identifier and returns the length of it.
// If p does not point to a valid identifier, 0 is returned.
static int read_ident(char *start) {
    char    *p = start;
    uint32_t c;
    if (!try_decode_utf8(&p, p, &c) || !is_ident1(c))
        return 0;

    for (;;) {
        char *q;
        if (!try_decode_utf8(&q, p, &c) || !is_ident2(c))
            return p - start;
        p = q;
    }
}

static int from_hex(char c) {
    if ('0' <= c && c <= '9')
        return c - '0';
    if ('a' <= c && c <= 'f')
        return c - 'a' + 10;
    return c - 'A' + 10;
}

// Read a punctuator token from p and returns its length.
static int read_punct(VirtualMachine *vm, char *p) {
    static char *kw[] = {
        // Digraphs (C23 §6.4.6) — must precede any operator they overlap with
        "%:%:", "<:", ":>", "<%", "%>", "%:", "<<=", ">>=", "...", "==",
        "!=",   "<=", ">=", "->", "+=", "-=", "*=",  "/=",  "++",  "--",
        "%=",   "&=", "|=", "^=", "&&", "||", "<<",  ">>",  "##",
    };

    for (int i = 0; i < sizeof(kw) / sizeof(*kw); i++)
        if (startswith(vm, p, kw[i]))
            return strlen(kw[i]);

    return ispunct(*p) ? 1 : 0;
}

static HashMap        keyword_map;
static pthread_once_t keyword_map_once = PTHREAD_ONCE_INIT;

static void init_keyword_map(void) {
    static char *kw[] = {
        "return",
        "if",
        "else",
        "for",
        "while",
        "int",
        "sizeof",
        "char",
        "struct",
        "union",
        "short",
        "long",
        "void",
        "typedef",
        "_Bool",
        "enum",
        "static",
        "goto",
        "break",
        "continue",
        "switch",
        "case",
        "default",
        "extern",
        "_Alignof",
        "_Alignas",
        "__alignof__",
        "__alignof",
        "do",
        "signed",
        "unsigned",
        "const",
        "volatile",
        "auto",
        "__auto_type",
        "register",
        "restrict",
        "__restrict",
        "__restrict__",
        "_Noreturn",
        "float",
        "double",
        "typeof",
        "typeof_unqual",
        "__typeof",
        "__typeof__",
        "asm",
        "_Thread_local",
        "__thread",
        "_Atomic",
        "__attribute__",
        "_Static_assert",
        "static_assert",
        "constexpr",
        "__block",
        "_Complex",
        "_Imaginary", // Apple Blocks extension and C99 complex
        "bool",
        "true",
        "false",
        "nullptr",
        "thread_local",
        "alignas",
        "alignof", // C23 keywords
        "_BitInt",
        "_Decimal32",
        "_Decimal64",
        "_Decimal128", // C23 types
        "_Float16",
    };

    for (int i = 0; i < sizeof(kw) / sizeof(*kw); i++)
        hashmap_put_borrowed(&keyword_map, kw[i], (void *)1);
}

bool is_keyword_name(const char *name, int len) {
    pthread_once(&keyword_map_once, init_keyword_map);
    return hashmap_get2(&keyword_map, name, len);
}

static bool is_keyword(Token *tok) {
    return is_keyword_name(tok->loc, tok->len);
}

// The largest value of the character type of a literal that starts at `p`.
static uint32_t literal_max(const char *p) {
    if (*p == 'L' || *p == 'U')
        return UINT32_MAX;
    return *p == 'u' && p[1] != '8' ? UINT16_MAX : UINT8_MAX;
}

// Skipped text may hold a wrong escape, so this only marks it: `bad_escape` for
// a `\x` with no digits, `big_escape` for a value above `max`.
static int read_escaped_char(char **new_pos, char *p, uint32_t max,
                             Token *marks) {
    if ('0' <= *p && *p <= '7') {
        // Read an octal number.
        int c = *p++ - '0';
        if ('0' <= *p && *p <= '7') {
            c = (c << 3) + (*p++ - '0');
            if ('0' <= *p && *p <= '7')
                c = (c << 3) + (*p++ - '0');
        }
        marks->big_escape |= (uint32_t)c > max;
        *new_pos = p;
        return c;
    }

    if (*p == 'x') {
        // Read a hexadecimal number.
        p++;
        if (!isxdigit(*p))
            marks->bad_escape = true;

        uint32_t c = 0;
        for (; isxdigit(*p); p++) {
            marks->big_escape |= c > max >> 4;
            c                  = (c << 4) + from_hex(*p);
        }
        *new_pos = p;
        return c;
    }

    *new_pos = p + 1;

    // Escape sequences are defined using themselves here. E.g.
    // '\n' is implemented using '\n'. This tautological definition
    // works because the compiler that compiles our compiler knows
    // what '\n' actually is. In other words, we "inherit" the ASCII
    // code of '\n' from the compiler that compiles our compiler,
    // so we don't have to teach the actual code here.
    //
    // This fact has huge implications not only for the correctness
    // of the compiler but also for the security of the generated code.
    // For more info, read "Reflections on Trusting Trust" by Ken Thompson.
    // https://github.com/rui314/chibicc/wiki/thompson1984.pdf
    switch (*p) {
        case 'a':
            return '\a';
        case 'b':
            return '\b';
        case 't':
            return '\t';
        case 'n':
            return '\n';
        case 'v':
            return '\v';
        case 'f':
            return '\f';
        case 'r':
            return '\r';
            // [GNU] \e for the ASCII escape character is a GNU C extension.
        case 'e':
            return 27;
        default:
            return *p;
    }
}

// The closing quote on this line, or NULL.
static char *find_closing_quote(char *p, char quote) {
    for (; *p != quote; p++) {
        if (*p == '\\')
            p++;
        if (*p == '\n' || *p == '\0')
            return NULL;
    }
    return p;
}

static Token *read_stray_quote(VirtualMachine *vm, char *start) {
    return new_token(vm, TK_STRAY, start, start + strcspn(start, "\n"));
}

bool cc_is_stray_quote(const Token *tok) {
    return memchr(tok->loc, '\'', tok->len) || memchr(tok->loc, '"', tok->len);
}

static void stray_error(VirtualMachine *vm, Token *tok) {
    if (cc_is_stray_quote(tok))
        error_tok(vm, tok, "unclosed %s literal",
                  tok->loc[strcspn(tok->loc, "\"'")] == '"' ? "string"
                                                           : "char");
    char    *end;
    uint32_t c;
    error_tok(vm, tok,
              try_decode_utf8(&end, tok->loc, &c) ? "invalid token"
                                                  : "invalid UTF-8 sequence");
}

// Points at the escape or byte that marked a literal, whose characters go up to
// `max`.
static void bad_literal_error(VirtualMachine *vm, Token *tok, uint32_t max) {
    Token marks = {};
    char *p = tok->loc;
    while (p < tok->loc + tok->len) {
        char    *next;
        uint32_t c;
        if (*p == '\\') {
            read_escaped_char(&next, p + 1, max, &marks);
            if (marks.bad_escape || marks.big_escape)
                break;
        } else if (!try_decode_utf8(&next, p, &c)) {
            if (tok->bad_utf8)
                break;
            next = p + 1;
        }
        p = next;
    }
    Token at   = *tok;
    at.col_no += p - at.loc;
    at.loc     = p;
    error_tok(vm, &at,
              marks.bad_escape   ? "invalid hex escape sequence"
              : marks.big_escape ? "escape sequence is out of range"
                                 : "invalid UTF-8 sequence");
}

void cc_report_deferred(VirtualMachine *vm, Token *tok) {
    if (tok->kind == TK_STRAY)
        stray_error(vm, tok);
    if (tok->bad_escape || tok->big_escape || tok->bad_utf8)
        bad_literal_error(vm, tok, literal_max(tok->loc));
    if (tok->multichar && tok->loc[0] != '\'')
        error_tok(vm, tok,
                  "multi-character character constant cannot have an "
                  "encoding prefix");
    if (tok->u8_char)
        warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                 "u8 character literals are a C23 extension");
    if (tok->multichar)
        warn_tok(vm, tok, CCCC_WARN_MULTICHAR,
                 "multi-character character constant");
    if (tok->long_char)
        warn_tok(vm, tok, CCCC_WARN_MULTICHAR,
                 "character constant too long for its type");
    // A stream may be converted more than once.
    tok->u8_char = tok->multichar = tok->long_char = false;
}

// An undecodable byte stands for itself.
static uint32_t read_utf8_char(char **p, bool *bad) {
    uint32_t c;
    if (try_decode_utf8(p, *p, &c))
        return c;
    *bad = true;
    return (unsigned char)*(*p)++;
}

static bool has_bad_utf8(char *p, char *end) {
    bool bad = false;
    while (p < end)
        read_utf8_char(&p, &bad);
    return bad;
}

void cc_require_utf8(VirtualMachine *vm, Token *tok) {
    if (!has_bad_utf8(tok->loc, tok->loc + tok->len))
        return;
    Token at    = *tok;
    at.bad_utf8 = true;
    cc_report_deferred(vm, &at);
}

static Token *read_string_literal(VirtualMachine *vm, char *start,
                                  char *quote) {
    char *end = find_closing_quote(quote + 1, '"');
    if (!end)
        return read_stray_quote(vm, start);
    char *buf = arena_alloc(&vm->compiler.parser_arena, end - quote);
    memset(buf, 0, end - quote);
    int   len   = 0;
    Token marks = {};

    for (char *p = quote + 1; p < end;) {
        if (*p == '\\')
            buf[len++] = read_escaped_char(&p, p + 1, UINT8_MAX, &marks);
        else
            buf[len++] = *p++;
    }

    Token *tok      = new_token(vm, TK_STR, start, end + 1);
    bool   is_utf8  = quote != start;
    Type  *elem     = copy_type(
        vm, is_utf8 && vm->compiler.c_std >= CCCC_STD_C23 ? ty_uchar : ty_char);
    elem->is_const  = true;
    tok->bad_escape = marks.bad_escape;
    tok->big_escape = marks.big_escape;
    tok->bad_utf8   = is_utf8 && has_bad_utf8(quote + 1, end);
    tok_lit_mut(vm, tok)->ty        = array_of(vm, elem, len + 1);
    tok_lit_mut(vm, tok)->str       = buf;
    return tok;
}

// Read a UTF-8-encoded string literal and transcode it in UTF-16.
//
// UTF-16 is yet another variable-width encoding for Unicode. Code
// points smaller than U+10000 are encoded in 2 bytes. Code points
// equal to or larger than that are encoded in 4 bytes. Each 2 bytes
// in the 4 byte sequence is called "surrogate", and a 4 byte sequence
// is called a "surrogate pair".
static Token *read_utf16_string_literal(VirtualMachine *vm, char *start,
                                        char *quote) {
    char     *end = find_closing_quote(quote + 1, '"');
    if (!end)
        return read_stray_quote(vm, start);
    uint16_t *buf = arena_alloc(&vm->compiler.parser_arena, 2 * (end - start));
    memset(buf, 0, 2 * (end - start));
    int   len      = 0;
    Token marks    = {};
    bool  bad_utf8 = false;

    for (char *p = quote + 1; p < end;) {
        if (*p == '\\') {
            buf[len++] = read_escaped_char(&p, p + 1, UINT16_MAX, &marks);
            continue;
        }

        uint32_t c = read_utf8_char(&p, &bad_utf8);
        if (c < 0x10000) {
            // Encode a code point in 2 bytes.
            buf[len++] = c;
        } else {
            // Encode a code point in 4 bytes.
            c          -= 0x10000;
            buf[len++]  = 0xd800 + ((c >> 10) & 0x3ff);
            buf[len++]  = 0xdc00 + (c & 0x3ff);
        }
    }

    Token *tok      = new_token(vm, TK_STR, start, end + 1);
    tok->bad_escape = marks.bad_escape;
    tok->big_escape = marks.big_escape;
    tok->bad_utf8   = bad_utf8;
    tok_lit_mut(vm, tok)->ty    = array_of(vm, ty_ushort, len + 1);
    tok_lit_mut(vm, tok)->str   = (char *)buf;
    return tok;
}

// Read a UTF-8-encoded string literal and transcode it in UTF-32.
//
// UTF-32 is a fixed-width encoding for Unicode. Each code point is
// encoded in 4 bytes.
static Token *read_utf32_string_literal(VirtualMachine *vm, char *start,
                                        char *quote, Type *ty) {
    char     *end = find_closing_quote(quote + 1, '"');
    if (!end)
        return read_stray_quote(vm, start);
    uint32_t *buf = arena_alloc(&vm->compiler.parser_arena, 4 * (end - quote));
    memset(buf, 0, 4 * (end - quote));
    int   len      = 0;
    Token marks    = {};
    bool  bad_utf8 = false;

    for (char *p = quote + 1; p < end;) {
        if (*p == '\\')
            buf[len++] = read_escaped_char(&p, p + 1, UINT32_MAX, &marks);
        else
            buf[len++] = read_utf8_char(&p, &bad_utf8);
    }

    Token *tok      = new_token(vm, TK_STR, start, end + 1);
    tok->bad_escape = marks.bad_escape;
    tok->big_escape = marks.big_escape;
    tok->bad_utf8   = bad_utf8;
    tok_lit_mut(vm, tok)->ty    = array_of(vm, ty, len + 1);
    tok_lit_mut(vm, tok)->str   = (char *)buf;
    return tok;
}

static Token *read_char_literal(VirtualMachine *vm, char *start, char *quote,
                                Type *ty) {
    char *p = quote + 1;
    // A quote right after the opening one is the character, not the end.
    char *end = find_closing_quote(*p == '\'' ? p + 1 : p, '\'');
    if (!end)
        return read_stray_quote(vm, start);

    // A plain constant is a sequence of bytes, a prefixed one of code points.
    bool     plain    = quote == start;
    Token    marks    = {};
    bool     bad_utf8 = false;
    uint32_t bytes    = 0;
    int      first    = 0;
    int      count    = 0;
    do {
        int c;
        if (*p == '\\')
            c = read_escaped_char(&p, p + 1, literal_max(start), &marks);
        else if (plain)
            c = (unsigned char)*p++;
        else
            c = read_utf8_char(&p, &bad_utf8);
        if (count++ == 0)
            first = c;
        bytes = bytes << 8 | (c & 0xff);
    } while (p < end);

    int64_t val = first;
    if (plain)
        val = count == 1 ? (signed char)first : (int32_t)bytes;

    Token *tok      = new_token(vm, TK_NUM, start, end + 1);
    tok->bad_escape = marks.bad_escape;
    tok->big_escape = marks.big_escape;
    tok->bad_utf8   = bad_utf8;
    tok->multichar  = count > 1 && !marks.bad_escape && !bad_utf8;
    tok->long_char  = plain && tok->multichar && count > 4;
    tok_lit_mut(vm, tok)->val   = val;
    tok_lit_mut(vm, tok)->ty    = ty;
    return tok;
}

// Compute the exact bit length (size of the minimal unsigned binary
// representation) of a nonnegative integer given as a digit string (no
// prefix, no suffix, no separators) in the given base. Returns 0 if the
// value is zero. Used to infer wb/uwb _BitInt width directly from the
// digit text, since materializing the value as an int64_t (as the rest of
// convert_pp_int does) truncates anything wider than 64 bits.
static int wide_digits_bit_length(const char *digits, int ndigits, int base) {
    int start = 0;
    while (start < ndigits && digits[start] == '0')
        start++;
    if (start == ndigits)
        return 0; // value is zero

    if (base == 2 || base == 8 || base == 16) {
        // Exact O(ndigits) shortcut: each digit maps to a fixed bit count.
        int  bits_per_digit = (base == 2) ? 1 : (base == 8) ? 3 : 4;
        char c              = digits[start];
        int  digit_val      = (c >= '0' && c <= '9')   ? c - '0'
                              : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                                                       : c - 'A' + 10;
        int  leading_bits   = 32 - __builtin_clz((unsigned)digit_val);
        return leading_bits + (ndigits - start - 1) * bits_per_digit;
    }

    // base 10: no linear shortcut exists, so accumulate the full value at
    // compile time (in the compiler's own process, not the target VM) into
    // a word array sized to comfortably cover BITINT_MAXWIDTH, then find
    // the highest set bit.
    enum { MAX_WIDE_WORDS = 65535 / 64 + 4 };
    uint64_t words[MAX_WIDE_WORDS];
    memset(words, 0, sizeof(words));
    for (int i = start; i < ndigits; i++) {
        uint64_t carry = (uint64_t)(digits[i] - '0');
        for (int w = 0; w < MAX_WIDE_WORDS; w++) {
            __uint128_t prod = (__uint128_t)words[w] * 10 + carry;
            words[w]         = (uint64_t)prod;
            carry            = (uint64_t)(prod >> 64);
        }
    }
    for (int w = MAX_WIDE_WORDS - 1; w >= 0; w--) {
        if (words[w] != 0)
            return w * 64 + (64 - __builtin_clzll(words[w]));
    }
    return 0;
}

static bool convert_pp_int(VirtualMachine *vm, Token *tok) {
    char *p = tok->loc;

    // Read a binary, octal, decimal or hexadecimal number.
    int base = 10;
    if (!strncasecmp(p, "0x", 2) && isxdigit(p[2])) {
        p    += 2;
        base  = 16;
    } else if (!strncasecmp(p, "0b", 2) && (p[2] == '0' || p[2] == '1')) {
        if (vm->compiler.c_std < CCCC_STD_C23)
            warn_tok(vm, tok, CCCC_WARN_PEDANTIC,
                     "binary integer literals are a C23 extension");
        p    += 2;
        base  = 2;
    } else if (*p == '0') {
        base = 8;
    }

    // a pp-number that is actually a floating constant (has a
    // decimal point, or an exponent letter appropriate to this base --
    // 'e'/'E' for octal/decimal, 'p'/'P' for hex; binary literals have no
    // floating-point form in C) must fall through to convert_pp_number's
    // strtold() path instead of being misparsed here. Checked over the
    // *whole* raw token before any digit-run collection below, so a case
    // like "08.5" (an invalid octal digit '8' followed by a decimal
    // point) is recognized as a float before the invalid-digit check
    // further down ever sees the '8'.
    //
    // This is the actual root cause of: the digit-collection loop
    // below treats 'e'/'E' as ordinary alnum digits (isalnum('e') is
    // true) and swallows a whole exponent like "1e10" into `cleaned`,
    // then strtoul() only consumes the leading "1" -- but the old code
    // trusted the *collected* length as bytes-consumed rather than
    // checking where strtoul() actually stopped, so "1e10" silently
    // "succeeded" as the integer 1 and never reached strtold().
    for (char *s = tok->loc; s < tok->loc + tok->len; s++) {
        if (*s == '.')
            return false;
        if ((base == 8 || base == 10) && (*s == 'e' || *s == 'E'))
            return false;
        if (base == 16 && (*s == 'p' || *s == 'P'))
            return false;
    }

    // C23: Remove digit separators (single quotes) before parsing
    // e.g., 1'000'000 becomes 1000000
    // Sized to tok->len+1 (an upper bound on digit count) rather than a
    // fixed 256-byte buffer, so very long literals (e.g. a 65535-bit binary
    // wb literal) aren't silently truncated.
    char *cleaned =
        arena_alloc(&vm->compiler.parser_arena, (size_t)tok->len + 1);
    int j = 0;
    for (char *s = p; *s; s++) {
        if (*s == '\'') {
            if (vm->compiler.c_std < CCCC_STD_C23)
                error_tok(vm, tok,
                          "digit separators are not available before C23");
            continue;
        }
        // Stop at suffix (L, U, l, u) or non-alphanumeric
        if (!isalnum(*s))
            break;
        // Stop at suffix letters (L/U for existing suffixes; W for C23 wb/uwb)
        if ((*s == 'L' || *s == 'l' || *s == 'U' || *s == 'u' || *s == 'W' ||
             *s == 'w') &&
            j > 0)
            break;
        cleaned[j++] = *s;
    }
    cleaned[j] = '\0';

    char   *end_in_cleaned;
    int64_t val = strtoul(cleaned, &end_in_cleaned, base);

    // The float case (an 'e'/'E'/'p'/'P' exponent letter) was already
    // ruled out by the whole-token scan above, so if strtoul() didn't
    // consume every character the collection loop gathered, it's a
    // genuine invalid digit for this base (e.g. '8' in an octal
    // constant, '2' in a binary constant) -- a hard error rather than
    // silently truncating to whatever strtoul managed to parse.
    if (j > 0 && end_in_cleaned != cleaned + j) {
        const char *base_name = base == 16  ? "hexadecimal"
                                : base == 8 ? "octal"
                                : base == 2 ? "binary"
                                            : "integer";
        error_tok(vm, tok, "invalid digit '%c' in %s constant", *end_in_cleaned,
                  base_name);
    }

    // Adjust p to point to the position in original string after digits
    // Count non-quote characters we consumed
    p = tok->loc + (base == 16 ? 2 : (base == 2 ? 2 : 0));
    for (int i = 0; i < j;) {
        if (*p == '\'') {
            p++; // Skip quote in original
        } else {
            p++;
            i++;
        }
    }

    // Read U, L or LL suffixes, plus C23 wb/uwb (_BitInt) suffixes.
    bool l  = false;
    bool ll = false;
    bool u  = false;
    bool wb = false;

    // wb/uwb must be checked before the single-u branch to avoid misparse.
    if ((p[0] == 'u' || p[0] == 'U') && (p[1] == 'w' || p[1] == 'W') &&
        (p[2] == 'b' || p[2] == 'B')) {
        p  += 3;
        wb  = true;
        u   = true;
    } else if ((p[0] == 'w' || p[0] == 'W') && (p[1] == 'b' || p[1] == 'B')) {
        p  += 2;
        wb  = true;
    } else if (startswith(vm, p, "LLU") || startswith(vm, p, "LLu") ||
               startswith(vm, p, "llU") || startswith(vm, p, "llu") ||
               startswith(vm, p, "ULL") || startswith(vm, p, "Ull") ||
               startswith(vm, p, "uLL") || startswith(vm, p, "ull")) {
        p += 3;
        l = ll = u = true;
    } else if (!strncasecmp(p, "lu", 2) || !strncasecmp(p, "ul", 2)) {
        p += 2;
        l = u = true;
    } else if (startswith(vm, p, "LL") || startswith(vm, p, "ll")) {
        p  += 2;
        l   = true;
        ll  = true;
    } else if (*p == 'L' || *p == 'l') {
        p++;
        l = true;
    } else if (*p == 'U' || *p == 'u') {
        p++;
        u = true;
    }

    if (p != tok->loc + tok->len)
        return false;

    // C23 wb/uwb: produce the smallest _BitInt(N) that can hold the value.
    // Width is derived from the full-precision digit text (`cleaned`), not
    // from `val` (which is truncated to 64 bits by strtoul above) — this is
    // what lets literals like 123456789012345678901234567890wb infer a
    // correct width beyond 64 bits instead of silently wrapping.
    if (wb) {
        int vbits = wide_digits_bit_length(cleaned, j, base);
        int width;
        if (u) {
            // unsigned _BitInt(N): minimum bits needed (at least 1)
            width = (vbits == 0) ? 1 : vbits;
        } else {
            // signed _BitInt(N): value bits + 1 sign bit (minimum 2)
            width = (vbits + 1 < 2) ? 2 : vbits + 1;
        }
        tok->kind = TK_NUM;
        tok_lit_mut(vm, tok)->val  = val;
        tok_lit_mut(vm, tok)->ty   = bitint_type(vm, tok, width, u);
        if (width > 64) {
            tok_lit_mut(vm, tok)->wide_digits = cleaned;
            tok_lit_mut(vm, tok)->wide_base   = base;
        }
        return true;
    }

    // Infer a type.
    Type *ty;
    if (base == 10) {
        if (l && u)
            ty = ll ? ty_ullong : ty_ulong;
        else if (l)
            ty = ll ? ty_llong : ty_long;
        else if (u)
            ty = (val >> 32) ? ty_ulong : ty_uint;
        else
            ty = (val >> 31) ? ty_long : ty_int;
    } else {
        if (l && u)
            ty = ll ? ty_ullong : ty_ulong;
        else if (l)
            ty = (val >> 63) ? (ll ? ty_ullong : ty_ulong)
                             : (ll ? ty_llong : ty_long);
        else if (u)
            ty = (val >> 32) ? ty_ulong : ty_uint;
        else if (val >> 63)
            ty = ty_ulong;
        else if (val >> 32)
            ty = ty_long;
        else if (val >> 31)
            ty = ty_uint;
        else
            ty = ty_int;
    }

    tok->kind = TK_NUM;
    tok_lit_mut(vm, tok)->val  = val;
    tok_lit_mut(vm, tok)->ty   = ty;
    return true;
}

// The definition of the numeric literal at the preprocessing stage
// is more relaxed than the definition of that at the later stages.
// In order to handle that, a numeric literal is tokenized as a
// "pp-number" token first and then converted to a regular number
// token after preprocessing.
//
// This function converts a pp-number token to a regular number token.
static void convert_pp_number(VirtualMachine *vm, Token *tok) {
    // Try to parse as an integer constant.
    if (convert_pp_int(vm, tok))
        return;

    // If it's not an integer, it must be a floating point constant.
    //
    // strtold has no knowledge of C23 digit separators (single
    // quotes) and simply stops at the first one, so a literal like
    // "1'000e5" would otherwise only parse "1" and leave the rest
    // unconsumed. Strip separators into a clean buffer first, the same way
    // convert_pp_int already does, and call strtold() on that instead.
    char *cleaned =
        arena_alloc(&vm->compiler.parser_arena, (size_t)tok->len + 1);
    int j = 0;
    for (char *s = tok->loc; s < tok->loc + tok->len; s++) {
        if (*s == '\'') {
            if (vm->compiler.c_std < CCCC_STD_C23)
                error_tok(vm, tok,
                          "digit separators are not available before C23");
            continue;
        }
        cleaned[j++] = *s;
    }
    cleaned[j] = '\0';

    char       *end;
    long double val = strtold(cleaned, &end);

    // C23 decimal-floating-constant suffixes df/DF/dd/DD/dl/DL
    // exact-case pairs only, no mixed case, per the grammar. strtold() is
    // still used to locate where the numeric text ends (a plain decimal
    // digit sequence like "1" in "1dd" is valid strtold() syntax too), but
    // its *value* is discarded for a decimal literal: strtold() would
    // binary-round the value, defeating the point of a decimal type.
    // tok->fval is left at 0.0 and tok->dec_digits carries the verbatim
    // (separator-stripped) digit text instead, which the lowered output
    // spells as written. A hex-float mantissa never takes a
    // decimal suffix -- decimal-floating-constant is a distinct grammar
    // production from hexadecimal-floating-constant -- so "0x1p3df" is
    // rejected below exactly like today's "0x1p3d" would be.
    bool is_hex = cleaned[0] == '0' && (cleaned[1] == 'x' || cleaned[1] == 'X');
    Type *dec_ty = NULL;
    if (!is_hex && end[0] && end[1]) {
        if ((end[0] == 'd' && end[1] == 'f') ||
            (end[0] == 'D' && end[1] == 'F'))
            dec_ty = ty_decimal32;
        else if ((end[0] == 'd' && end[1] == 'd') ||
                 (end[0] == 'D' && end[1] == 'D'))
            dec_ty = ty_decimal64;
        else if ((end[0] == 'd' && end[1] == 'l') ||
                 (end[0] == 'D' && end[1] == 'L'))
            dec_ty = ty_decimal128;
    }

    if (dec_ty) {
        if (vm->compiler.c_std < CCCC_STD_C23)
            error_tok(vm, tok,
                      "_Decimal literal suffixes are not available before C23");
        char *digits_end  = end; // numeric text ends here, before the suffix
        end              += 2;
        if (cleaned + j != end)
            error_tok(vm, tok, "invalid numeric constant");
        size_t digit_len = (size_t)(digits_end - cleaned);
        char  *digits = arena_alloc(&vm->compiler.parser_arena, digit_len + 1);
        memcpy(digits, cleaned, digit_len);
        digits[digit_len] = '\0';
        tok->kind         = TK_NUM;
        tok_lit_mut(vm, tok)->fval       = 0.0; // deliberately not strtold's value -- see above
        tok_lit_mut(vm, tok)->dec_digits = digits;
        tok_lit_mut(vm, tok)->ty         = dec_ty;
        return;
    }

    Type *ty;
    if ((*end == 'f' || *end == 'F') && end[1] == '1' && end[2] == '6') {
        ty   = ty_float16;
        val  = cccc_f16_to_double(cccc_f16_from_double(strtod(cleaned, NULL)));
        end += 3;
    } else if (*end == 'f' || *end == 'F') {
        ty = ty_float;
        end++;
    } else if (*end == 'l' || *end == 'L') {
        ty = ty_ldouble;
        end++;
    } else {
        ty = ty_double;
    }

    if (cleaned + j != end)
        error_tok(vm, tok, "invalid numeric constant");

    tok->kind = TK_NUM;
    tok_lit_mut(vm, tok)->fval = val;
    tok_lit_mut(vm, tok)->ty   = ty;
}

bool cc_pp_number_is_int(VirtualMachine *vm, Token *tok) {
    Token copy = {0};
    token_assign(vm, &copy, tok);
    if (copy.kind == TK_PP_NUM) {
        copy.lit = NULL;
        convert_pp_number(vm, &copy);
    }
    return is_integer(tok_lit(&copy)->ty);
}

// Check whether a newly-recognised keyword is available in the selected -std.
// Returns true if the keyword is allowed; on false the caller should downgrade
// the token to TK_IDENT.  Emits an error_tok for reserved-name violations.
// Tokens from macro expansion (t->origin != NULL) are exempt — those come from
// header macros that abstract over standard versions.
static bool keyword_std_ok(VirtualMachine *vm, Token *t) {
    if (t->origin)
        return true;
    CStdVersion s   = vm->compiler.c_std;
    int         len = t->len;
    char       *kw  = t->loc;

#define KW(str) (len == (int)sizeof(str) - 1 && memcmp(kw, str, len) == 0)

    // C99 reserved names — illegal below C99 (fire when --std=c89 is selected)
    if (s < CCCC_STD_C99) {
        if (KW("restrict"))
            error_tok(vm, t, "'%.*s' is not available before C99", len, kw);
        if (KW("_Bool"))
            error_tok(vm, t, "'_Bool' is not available before C99");
        if (KW("_Complex") || KW("_Imaginary"))
            error_tok(vm, t, "'%.*s' is not available before C99", len, kw);
    }

    // C11 reserved names — illegal below C11
    if (s < CCCC_STD_C11) {
        if (KW("_Alignof") || KW("_Alignas"))
            error_tok(vm, t, "'%.*s' is not available before C11", len, kw);
        if (KW("_Noreturn"))
            warn_tok(vm, t, CCCC_WARN_PEDANTIC,
                     "'_Noreturn' is not available before C11");
        if (KW("_Thread_local"))
            error_tok(vm, t, "'%.*s' is not available before C11", len, kw);
        if (KW("_Atomic"))
            error_tok(vm, t, "'_Atomic' is not available before C11");
        if (KW("_Static_assert"))
            error_tok(vm, t, "'_Static_assert' is not available before C11");
    }

    // C23 keywords that were valid identifiers in earlier standards — downgrade
    if (s < CCCC_STD_C23) {
        if (KW("constexpr") || KW("static_assert"))
            return false;
        if (KW("bool") || KW("true") || KW("false") || KW("nullptr") ||
            KW("thread_local") || KW("alignas") || KW("alignof"))
            return false;
        if (KW("_BitInt") || KW("_Decimal32") || KW("_Decimal64") ||
            KW("_Decimal128"))
            error_tok(vm, t, "'%.*s' is not available before C23", len, kw);
    }

#undef KW
    return true;
}

static bool joins_wide_literal(Token *t) {
    for (; t->kind == TK_STR; t = t->next)
        if (tok_lit(t)->ty->base->size > 1)
            return true;
    return false;
}

void convert_pp_tokens(VirtualMachine *vm, Token *tok) {
    bool in_strings = false, wide = false;
    for (Token *t = tok; t->kind != TK_EOF; t = t->next) {
        if (t->kind == TK_STR && !in_strings)
            wide = joins_wide_literal(t);
        in_strings = t->kind == TK_STR;
        // Joining reads the literal again, with room for larger escapes.
        if (in_strings && wide && tok_lit(t)->ty->base->size == 1)
            t->big_escape = false;
        if (is_keyword(t)) {
            t->kind = TK_KEYWORD;
            if (!keyword_std_ok(vm, t))
                t->kind = TK_IDENT;
        } else if (t->kind == TK_PP_NUM)
            convert_pp_number(vm, t);
        cc_report_deferred(vm, t);
    }
}

// Initialize line info for all tokens. Columns are measured from the previous
// token on the same line, so a line costs O(length) rather than O(length x
// tokens).
static void add_line_numbers(VirtualMachine *vm, Token *tok) {
    char *p          = vm->compiler.current_file->contents;
    char *line_start = p;
    int   n          = vm->compiler.current_file->first_line;
    char *col_from   = p;
    int   col        = 1;

    for (Token *t = tok;; t = t->next) {
        while (p < t->loc) {
            if (*p == '\n') {
                n++;
                line_start = p + 1;
            }
            p++;
        }
        if (col_from < line_start || col_from > t->loc) {
            col_from = line_start;
            col      = 1;
        }
        col        += display_width(vm, col_from, t->loc - col_from);
        col_from    = t->loc;
        t->line_no  = n;
        t->col_no   = col;
        if (t->kind == TK_EOF)
            break;
    }
}

Token *tokenize_string_literal(VirtualMachine *vm, Token *tok, Type *basety) {
    Token *t;
    if (basety->size == 2)
        t = read_utf16_string_literal(vm, tok->loc, tok->loc);
    else
        t = read_utf32_string_literal(vm, tok->loc, tok->loc, basety);
    // Widening decodes bytes the narrow literal took as they were.
    if (t->bad_utf8 || t->big_escape) {
        Token at    = *tok;
        at.bad_utf8 = t->bad_utf8;
        bad_literal_error(vm, &at,
                          basety->size == 2 ? UINT16_MAX : UINT32_MAX);
    }
    t->next = tok->next;
    return t;
}

// Backtick text: `...` on one line, ```...``` over several, with an optional
// reader name from `start` to `quote`. Backslashes pair up as in a C string,
// but only \` is rewritten.
static Token *read_raw_text(VirtualMachine *vm, char *start, char *quote) {
    bool  fence = startswith(vm, quote, "```");
    int   delim = fence ? 3 : 1;
    char *body  = quote + delim;
    if (fence && *body == '\n')
        body++;

    char *end = body;
    for (; fence ? !startswith(vm, end, "```") : *end != '`'; end++) {
        if (!*end || (!fence && *end == '\n'))
            error_at(vm, quote, "unterminated backtick text");
        if (*end == '\\' && end[1])
            end++;
    }

    char *text = arena_alloc(&vm->compiler.parser_arena, end - body + 1);
    char *out  = text;
    for (char *p = body; p < end; p++) {
        if (*p == '\\') {
            if (p[1] != '`')
                *out++ = *p;
            p++;
        }
        *out++ = *p;
    }
    *out                           = '\0';

    Token *tok                     = new_token(vm, TK_RAW, start, end + delim);
    tok_lit_mut(vm, tok)->str      = text;
    tok_lit_mut(vm, tok)->name_len = quote - start;
    return tok;
}

// Past `word` and the blanks after it; NULL if `p` does not start with it.
static char *eat_word(char *p, const char *word) {
    size_t n = strlen(word);
    if (strncmp(p, word, n) || isalnum((unsigned char)p[n]) || p[n] == '_')
        return NULL;
    for (p += n; *p == ' ' || *p == '\t'; p++) {}
    return p;
}

// Past `# pragma cccc <word>` starting at `p`, or NULL.
static char *eat_cccc_pragma(char *p, const char *word) {
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p++ != '#')
        return NULL;
    while (*p == ' ' || *p == '\t')
        p++;
    p = eat_word(p, "pragma");
    p = p ? eat_word(p, "cccc") : NULL;
    return p ? eat_word(p, word) : NULL;
}

static bool ends_line(const char *p) {
    return !*p || *p == '\n' || (p[0] == '/' && p[1] == '/');
}

// The span of reader text at `loc` in `file`, for diagnostics to point into.
static Token *reader_body(VirtualMachine *vm, File *file, char *loc, int len) {
    Token *body    = cc_token_alloc(vm);
    body->kind     = TK_RAW;
    body->file     = file;
    body->filename = file->display_name;
    body->loc      = loc;
    body->len      = len;
    body->line_no  = 1;
    for (char *p = file->contents; p < loc; p++)
        body->line_no += *p == '\n';
    return body;
}

// `#pragma cccc reader NAME` up to `#pragma cccc end`, as the raw text of a
// call of the reader. NULL if `p` does not open such a block.
static Token *read_reader_block(VirtualMachine *vm, char *p) {
    char *name = eat_cccc_pragma(p, "reader");
    if (!name)
        return NULL;
    int len = read_ident(name);
    if (!len)
        return NULL;
    char *after = name + len;
    while (*after == ' ' || *after == '\t')
        after++;
    if (!ends_line(after))
        return NULL;

    char *body = strchr(after, '\n');
    for (char *line = body ? ++body : NULL; line;) {
        char *end = eat_cccc_pragma(line, "end");
        char *eol = strchr(line, '\n');
        if (end && ends_line(end)) {
            Token *tok = new_token(vm, TK_RAW, name,
                                   eol ? eol : line + strlen(line));
            tok_lit_mut(vm, tok)->str =
                arena_strndup(vm, body, line - body);
            tok_lit_mut(vm, tok)->name_len = len;
            tok_lit_mut(vm, tok)->body     = reader_body(
                vm, vm->compiler.current_file, body, line - body);
            return tok;
        }
        line = eol ? eol + 1 : NULL;
    }
    error_at(vm, p, "'#pragma cccc reader' block needs '#pragma cccc end'");
}

static void add_line_comment(VirtualMachine *vm, File *file, char *loc) {
    LineComment *c = arena_alloc(&vm->compiler.parser_arena, sizeof(*c));
    *c             = (LineComment){.loc = loc};
    if (file->line_comments)
        file->line_comments_tail->next = c;
    else
        file->line_comments = c;
    file->line_comments_tail = c;
}

// Only for files whose contents live as long as the VM.
static void queue_line_comments(VirtualMachine *vm, File *file) {
    if (!file->line_comments)
        return;
    if (vm->compiler.commented_files)
        vm->compiler.commented_tail->next_commented = file;
    else
        vm->compiler.commented_files = file;
    vm->compiler.commented_tail = file;
}

void cc_skip_line_comments(File *file, char *from, char *to) {
    // Skips come in source order, so a head before `from` is the answer.
    if (file->line_comments && file->line_comments->loc < from)
        return;
    while (file->line_comments && file->line_comments->loc < to)
        file->line_comments = file->line_comments->next;
}

void cc_warn_line_comments(VirtualMachine *vm) {
    File *file                   = vm->compiler.commented_files;
    vm->compiler.commented_files = NULL;
    for (; file; file = file->next_commented) {
        if (!file->line_comments)
            continue;
        Token at = {.file = file, .loc = file->line_comments->loc};
        warn_tok(vm, &at, CCCC_WARN_PEDANTIC,
                 "'//' comments are a C99 extension");
    }
}

// Tokenize a given string and returns new tokens.
Token *tokenize(VirtualMachine *vm, File *file) {
    vm->compiler.current_file = file;

    char  *p                  = file->contents;
    Token  head               = {};
    Token *cur                = &head;

    vm->compiler.at_bol       = true;
    vm->compiler.has_space    = false;

    // State tracking for #include/#embed directives to preserve // in URLs
    bool after_include_directive = false; // True after we see #include/#embed
    bool in_include_path =
        false; // True when inside <...> or "..." of #include/#embed

    while (*p) {
        // Skip line comments (but NOT inside #include/#embed paths where
        // URLs may contain //)
        if (startswith(vm, p, "//") && !in_include_path) {
            if (vm->compiler.c_std < CCCC_STD_C99 &&
                (vm->compiler.warnings & CCCC_WARN_PEDANTIC))
                add_line_comment(vm, file, p);
            p += 2;
            while (*p && *p != '\n')
                p++;
            vm->compiler.has_space = true;
            continue;
        }

        // Skip block comments (also not inside #include/#embed paths)
        if (startswith(vm, p, "/*") && !in_include_path) {
            char *q = strstr(p + 2, "*/");
            if (!q)
                error_at(vm, p, "unclosed block comment");
            p                      = q + 2;
            vm->compiler.has_space = true;
            continue;
        }

        // Skip newline.
        if (*p == '\n') {
            p++;
            vm->compiler.at_bol    = true;
            vm->compiler.has_space = false;
            // Reset include directive state on newline
            after_include_directive = false;
            in_include_path         = false;
            continue;
        }

        // Skip whitespace characters.
        if (isspace(*p)) {
            p++;
            vm->compiler.has_space = true;
            continue;
        }

        if (*p == '#' && vm->compiler.at_bol) {
            Token *block = read_reader_block(vm, p);
            if (block) {
                cur = cur->next = block;
                p               = block->loc + block->len;
                continue;
            }
        }

        // Numeric literal
        if (isdigit(*p) || (*p == '.' && isdigit(p[1]))) {
            char *q = p++;
            for (;;) {
                if (p[0] && p[1] && strchr("eEpP", p[0]) && strchr("+-", p[1]))
                    p += 2;
                else if (isalnum(*p) || *p == '.' || *p == '_' ||
                         *p == '\'') // C23: digit separators
                    p++;
                else
                    break;
            }
            cur = cur->next = new_token(vm, TK_PP_NUM, q, p);
            continue;
        }

        // String literal
        if (*p == '"') {
            cur = cur->next  = read_string_literal(vm, p, p);
            p               += cur->len;
            continue;
        }

        // UTF-8 string literal
        if (startswith(vm, p, "u8\"")) {
            cur = cur->next  = read_string_literal(vm, p, p + 2);
            p               += cur->len;
            continue;
        }

        // UTF-16 string literal
        if (startswith(vm, p, "u\"")) {
            cur = cur->next  = read_utf16_string_literal(vm, p, p + 1);
            p               += cur->len;
            continue;
        }

        // Wide string literal
        if (startswith(vm, p, "L\"")) {
            cur = cur->next  = read_utf32_string_literal(vm, p, p + 1, ty_int);
            p               += cur->len;
            continue;
        }

        // UTF-32 string literal
        if (startswith(vm, p, "U\"")) {
            cur = cur->next  = read_utf32_string_literal(vm, p, p + 1, ty_uint);
            p               += cur->len;
            continue;
        }

        // Character literal
        if (*p == '\'') {
            cur = cur->next  = read_char_literal(vm, p, p, ty_int);
            p               += cur->len;
            continue;
        }

        // UTF-8 character literal (C23 u8'x')
        if (startswith(vm, p, "u8'")) {
            cur = cur->next  = read_char_literal(vm, p, p + 2, ty_uchar);
            cur->u8_char                      = vm->compiler.c_std <
                                                CCCC_STD_C23;
            tok_lit_mut(vm, cur)->val        &= 0xff;
            p               += cur->len;
            continue;
        }

        // UTF-16 character literal
        if (startswith(vm, p, "u'")) {
            cur = cur->next  = read_char_literal(vm, p, p + 1, ty_ushort);
            tok_lit_mut(vm, cur)->val        &= 0xffff;
            p               += cur->len;
            continue;
        }

        // Wide character literal
        if (startswith(vm, p, "L'")) {
            cur = cur->next  = read_char_literal(vm, p, p + 1, ty_int);
            p               += cur->len;
            continue;
        }

        // UTF-32 character literal
        if (startswith(vm, p, "U'")) {
            cur = cur->next  = read_char_literal(vm, p, p + 1, ty_uint);
            p               += cur->len;
            continue;
        }

        // Detect # at beginning of line (potential directive)
        if (vm->compiler.at_bol && *p == '#') {
            // Check if this is #include or #embed by peeking ahead; both
            // take a <path> or "path" operand whose URLs may contain //
            char *peek = p + 1;
            while (isspace(*peek) && *peek != '\n')
                peek++;
            bool is_include =
                strncmp(peek, "include", 7) == 0 &&
                (peek[7] == '\0' || (!isalnum(peek[7]) && peek[7] != '_'));
            bool is_embed =
                strncmp(peek, "embed", 5) == 0 &&
                (peek[5] == '\0' || (!isalnum(peek[5]) && peek[5] != '_'));
            if (is_include || is_embed) {
                after_include_directive = true;
            }
        }

        // Track entering/exiting path in #include/#embed directives
        // Handle both #include/#embed <...> and "..."
        if (after_include_directive) {
            if (*p == '<' || *p == '"') {
                in_include_path         = true;
                after_include_directive = false; // Clear the flag
            }
        }
        if (in_include_path) {
            if (*p == '>' || *p == '"') {
                in_include_path = false; // This char closes the path
            }
        }

        // Backtick text
        if (*p == '`') {
            cur = cur->next  = read_raw_text(vm, p, p);
            p               += cur->len;
            continue;
        }

        // Identifier or keyword
        int ident_len = read_ident(p);
        if (ident_len) {
            // A name touching a backtick is a reader call; a keyword is not.
            if (p[ident_len] == '`' && !is_keyword_name(p, ident_len)) {
                cur = cur->next  = read_raw_text(vm, p, p + ident_len);
                p               += cur->len;
                continue;
            }
            cur = cur->next  = new_token(vm, TK_IDENT, p, p + ident_len);
            p               += cur->len;
            // Check if we just tokenized "include" after #
            if (after_include_directive && ident_len == 7 &&
                strncmp(p - ident_len, "include", 7) == 0) {
                // Keep the flag set, we'll look for < or " next
            }
            continue;
        }

        // Punctuators
        int punct_len = read_punct(vm, p);
        if (punct_len) {
            cur = cur->next  = new_token(vm, TK_PUNCT, p, p + punct_len);
            p               += cur->len;
            continue;
        }

        // Neither: one character, or one byte if it does not decode.
        char    *stray_end;
        uint32_t c;
        if (!try_decode_utf8(&stray_end, p, &c))
            stray_end = p + 1;
        cur = cur->next = new_token(vm, TK_STRAY, p, stray_end);
        p               = stray_end;
    }

    cur = cur->next = new_token(vm, TK_EOF, p, p);
    add_line_numbers(vm, head.next);
    return head.next;
}

// Returns the contents of a given file.
static char *read_file(VirtualMachine *vm, char *path) {
    FILE *fp;

    if (strncmp(path, "-", sizeof("-")) == 0) {
        // By convention, read from stdin if a given filename is "-".
        fp = stdin;
    } else {
        fp = fopen(path, "r");
        if (!fp)
            return NULL;
    }

    char  *buf;
    size_t buflen;
    FILE  *out = open_memstream(&buf, &buflen);

    // Read the entire file.
    for (;;) {
        char buf2[4096];
        int  n = fread(buf2, 1, sizeof(buf2), fp);
        if (n == 0)
            break;
        fwrite(buf2, 1, n, out);
    }

    if (fp != stdin)
        fclose(fp);

    // Make sure that the last line is properly terminated with '\n'.
    fflush(out);
    if (buflen == 0 || buf[buflen - 1] != '\n')
        fputc('\n', out);
    fputc('\0', out);
    fclose(out);

    // Register buffer for cleanup
    strarray_push(&vm->compiler.file_buffers, buf);

    return buf;
}

// Read binary file without text processing (for #embed directive)
unsigned char *read_binary_file(VirtualMachine *vm, char *path,
                                size_t *out_size) {
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return NULL;

    // Get file size
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }

    long file_size = ftell(fp);
    if (file_size < 0) {
        fclose(fp);
        return NULL;
    }

    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }

    *out_size = (size_t)file_size;

    // Allocate buffer (use arena for automatic cleanup)
    unsigned char *buffer = arena_alloc(&vm->compiler.parser_arena, file_size);

    // Read entire file
    if (file_size > 0) {
        size_t bytes_read = fread(buffer, 1, file_size, fp);
        if (bytes_read != (size_t)file_size) {
            fclose(fp);
            error("failed to read file: %s", path);
        }
    }

    fclose(fp);
    return buffer;
}

File *new_file(VirtualMachine *vm, const char *name, int file_no, char *contents) {
    File *file = arena_alloc(&vm->compiler.parser_arena, sizeof(File));
    memset(file, 0, sizeof(File));
    file->name         = name;
    file->display_name = name;
    file->file_no      = file_no;
    file->contents     = contents;
    file->first_line   = 1;
    file->is_cccc_api  = cc_name_is_cccc_header(name);
    return file;
}

// A leading "#!" line would otherwise be parsed as a preprocessor directive.
// Overwrite it with spaces rather than deleting it so line and column numbers
// in diagnostics still match the physical file.
static void blank_shebang_line(char *p) {
    if (p[0] != '#' || p[1] != '!')
        return;
    for (; *p && *p != '\n'; p++)
        *p = ' ';
}

// Replaces \r or \r\n with \n.
static void canonicalize_newline(char *p) {
    int i = 0, j = 0;

    while (p[i]) {
        if (p[i] == '\r' && p[i + 1] == '\n') {
            i      += 2;
            p[j++]  = '\n';
        } else if (p[i] == '\r') {
            i++;
            p[j++] = '\n';
        } else {
            p[j++] = p[i++];
        }
    }

    p[j] = '\0';
}

// Removes backslashes followed by a newline.
static void remove_backslash_newline(char *p) {
    int i = 0, j = 0;

    // We want to keep the number of newline characters so that
    // the logical line number matches the physical one.
    // This counter maintain the number of newlines we have removed.
    int n = 0;

    while (p[i]) {
        if (p[i] == '\\' && p[i + 1] == '\n') {
            i += 2;
            n++;
        } else if (p[i] == '\n') {
            p[j++] = p[i++];
            for (; n > 0; n--)
                p[j++] = '\n';
        } else {
            p[j++] = p[i++];
        }
    }

    for (; n > 0; n--)
        p[j++] = '\n';
    p[j] = '\0';
}

static uint32_t read_universal_char(char *p, int len) {
    uint32_t c = 0;
    for (int i = 0; i < len; i++) {
        if (!isxdigit(p[i]))
            return 0;
        c = (c << 4) | from_hex(p[i]);
    }
    return c;
}

// Replace \u or \U escape sequences with corresponding UTF-8 bytes.
static void convert_universal_chars(VirtualMachine *vm, char *p) {
    char *q = p;

    while (*p) {
        if (startswith(vm, p, "\\u")) {
            uint32_t c = read_universal_char(p + 2, 4);
            if (c) {
                p += 6;
                q += encode_utf8(q, c);
            } else {
                *q++ = *p++;
            }
        } else if (startswith(vm, p, "\\U")) {
            uint32_t c = read_universal_char(p + 2, 8);
            if (c) {
                p += 10;
                q += encode_utf8(q, c);
            } else {
                *q++ = *p++;
            }
        } else if (p[0] == '\\') {
            *q++ = *p++;
            *q++ = *p++;
        } else {
            *q++ = *p++;
        }
    }

    *q = '\0';
}

// A file read from disk, listed for --watch, --deps-file and the debugger.
static File *add_input_file(VirtualMachine *vm, char *path, char *contents) {
    // A path read again replaces its entry rather than growing input_files.
    intptr_t slot = (intptr_t)hashmap_get(&vm->compiler.input_file_slots, path);
    // The caller's path may not outlive the Objs that name this file.
    File *file = new_file(vm, arena_strdup(vm, path),
                          slot ? (int)slot : vm->compiler.file_no + 1, contents);
    if (slot) {
        vm->compiler.input_files[slot - 1] = file;
        return file;
    }
    vm->compiler.input_files = realloc(
        vm->compiler.input_files,
        sizeof(char *) * (vm->compiler.file_no + 2));
    vm->compiler.input_files[vm->compiler.file_no]     = file;
    vm->compiler.input_files[vm->compiler.file_no + 1] = NULL;
    hashmap_put(&vm->compiler.input_file_slots, path,
                (void *)(intptr_t)(vm->compiler.file_no + 1));
    vm->compiler.file_no++;
    return file;
}

static char *skip_bom(char *p) {
    return strncmp(p, "\xef\xbb\xbf", 3) ? p : p + 3;
}

Token *cc_reader_file_token(VirtualMachine *vm, Token *name, Token *path,
                            char *resolved) {
    char *text = read_file(vm, resolved);
    if (!text)
        error_tok(vm, path, "cannot read '%s'", resolved);
    text = skip_bom(text);
    canonicalize_newline(text);
    File *file = add_input_file(vm, resolved, text);

    Token *tok = cc_token_alloc(vm);
    token_assign(vm, tok, name);
    tok->kind                      = TK_RAW;
    tok->len                       = path->loc + path->len - name->loc;
    tok->at_bol                    = true;
    tok->has_space                 = false;
    tok_lit_mut(vm, tok)->str      = text;
    tok_lit_mut(vm, tok)->name_len = name->len;
    tok_lit_mut(vm, tok)->body =
        reader_body(vm, file, text, (int)strlen(text));
    return tok;
}

Token *tokenize_file(VirtualMachine *vm, char *path, bool allow_shebang) {
    char *p = read_file(vm, path);
    if (!p)
        return NULL;

    p = skip_bom(p);

    canonicalize_newline(p);
    if (allow_shebang)
        blank_shebang_line(p);
    remove_backslash_newline(p);
    convert_universal_chars(vm, p);

    File  *file = add_input_file(vm, path, p);
    Token *tok  = tokenize(vm, file);
    queue_line_comments(vm, file);
    return tok;
}

// Tokenize an in-memory string (for embedded headers)
Token *tokenize_string(VirtualMachine *vm, const char *name, const char *contents) {
    return tokenize_string_at(vm, name, contents, 1);
}

Token *tokenize_string_at(VirtualMachine *vm, const char *name,
                          const char *contents, int first_line) {
    // Duplicate contents because tokenize may modify it
    char *p = arena_alloc(&vm->compiler.parser_arena, strlen(contents) + 1);
    strcpy(p, contents);

    canonicalize_newline(p);
    remove_backslash_newline(p);
    convert_universal_chars(vm, p);

    File *file = new_file(vm, name, -(vm->compiler.embedded_file_no + 1), p);
    file->first_line = first_line;
    vm->compiler.embedded_file_no++;

    Token *tok = tokenize(vm, file);
    queue_line_comments(vm, file);
    return tok;
}

static bool token_is_c23_attr_start(Token *tok) {
    return tok && equal(tok, "[") && tok->next && equal(tok->next, "[");
}

static bool token_is_gnu_attr_start(Token *tok) {
    return tok && equal(tok, "__attribute__") && tok->next &&
           equal(tok->next, "(") && tok->next->next &&
           equal(tok->next->next, "(");
}

static void copy_attr_name(Token *tok, char *buf, size_t cap) {
    if (!tok || cap == 0) {
        return;
    }
    size_t len = tok->len < (int)cap - 1 ? (size_t)tok->len : cap - 1;
    memcpy(buf, tok->loc, len);
    buf[len] = '\0';
}

static Token *find_c23_attr_close(Token *tok) {
    if (!token_is_c23_attr_start(tok))
        return NULL;
    int depth = 0;
    for (Token *p = tok->next->next; p && p->kind != TK_EOF; p = p->next) {
        if (equal(p, "["))
            depth++;
        else if (equal(p, "]")) {
            if (depth == 0 && p->next && equal(p->next, "]"))
                return p;
            depth--;
        }
    }
    return NULL;
}

static Token *find_gnu_attr_close(Token *tok) {
    if (!token_is_gnu_attr_start(tok))
        return NULL;
    int depth = 0;
    for (Token *p = tok->next->next->next; p && p->kind != TK_EOF;
         p        = p->next) {
        if (equal(p, "("))
            depth++;
        else if (equal(p, ")")) {
            if (depth == 0 && p->next && equal(p->next, ")"))
                return p;
            depth--;
        }
    }
    return NULL;
}

void cc_print_token_run(FILE *f, Token *start, Token *end) {
    bool need_space = false;
    for (Token *p = start; p && p != end; p = p->next) {
        bool punct = p->len == 1 && strchr("()[]{}.,:;", *p->loc);
        if (need_space && !punct && !(p->len == 1 && *p->loc == ')'))
            fputc(' ', f);
        fprintf(f, "%.*s", p->len, p->loc);
        need_space = !(p->len == 1 && strchr("([{:.", *p->loc));
    }
}

typedef enum { OUT_DROP, OUT_GNU, OUT_C23 } AttrOutKind;

// One `[ns::]name[(args)]` item of an attribute list; `end` is the following
// ',' or the list's closing token.
typedef struct {
    Token *ns;
    Token *name;
    Token *end;
} AttrItem;

typedef struct {
    AttrOutKind kind;
    Token      *ns;     // foreign namespace, spelled as written
    const char *rename; // name replacing the written one
} AttrOut;

static bool attr_ns_is(Token *ns, const char *name) {
    char dunder[32];
    snprintf(dunder, sizeof dunder, "__%s__", name);
    return ns && (equal(ns, name) || equal(ns, dunder));
}

static bool next_attr_item(Token **cur, Token *close, AttrItem *it) {
    Token *p = *cur;
    while (p != close && equal(p, ","))
        p = p->next;
    if (p == close)
        return false;
    it->ns = NULL;
    if (p->next != close &&
        (equal(p->next, "::") ||
         (equal(p->next, ":") && p->next->next && equal(p->next->next, ":")))) {
        it->ns = p;
        p      = equal(p->next, "::") ? p->next->next : p->next->next->next;
        if (p == close)
            return false;
    }
    it->name  = p;
    int depth = 0;
    for (; p != close && p->kind != TK_EOF; p = p->next) {
        if (equal(p, "(") || equal(p, "[") || equal(p, "{"))
            depth++;
        else if (equal(p, ")") || equal(p, "]") || equal(p, "}"))
            depth--;
        else if (depth == 0 && equal(p, ","))
            break;
    }
    it->end = p;
    *cur    = p;
    return true;
}

static Token *skip_attr_lists(Token *t) {
    for (Token *close;;) {
        if ((close = find_c23_attr_close(t)) || (close = find_gnu_attr_close(t)))
            t = close->next->next;
        else
            return t;
    }
}

static bool is_tag_keyword(Token *t) {
    return equal(t, "struct") || equal(t, "union") || equal(t, "enum");
}

// The struct, union or enum keyword of the definition an attribute list ending
// at `t` leads, or NULL.
static Token *led_definition(Token *t) {
    static char *const before[] = {
        "typedef", "static",    "extern",        "const",        "volatile",
        "auto",    "register",  "_Thread_local", "thread_local", "__thread",
        "_Atomic", "constexpr", "__extension__", "inline"};
    for (;;) {
        t         = skip_attr_lists(t);
        bool skip = false;
        for (size_t i = 0; !skip && i < sizeof(before) / sizeof(*before); i++)
            skip = equal(t, before[i]);
        if (!skip)
            break;
        t = t->next;
    }
    Token *keyword = t;
    if (!is_tag_keyword(t))
        return NULL;
    t = skip_attr_lists(t->next);
    if (t->kind == TK_IDENT)
        t = t->next;
    if (equal(keyword, "enum") && equal(t, ":"))
        while (t->kind == TK_IDENT || t->kind == TK_KEYWORD || equal(t, ":"))
            t = t->next;
    return equal(t, "{") ? keyword : NULL;
}

static bool is_layout_attr(const AttrItem *it) {
    const AttrDef *def = lookup_attr(it->name->loc, it->name->len);
    return def && (def->apply == attr_packed || def->apply == attr_aligned);
}

// `@packed` and `@aligned(N)` before a definition apply to its type; the host's
// spelling does so only after the keyword.
static bool attr_follows_keyword(VirtualMachine *vm, const AttrItem *it) {
    if (!attr_ns_is(it->ns, "cccc") ||
        (vm && find_attribute_macro(vm, it->ns, it->name)))
        return false;
    return is_layout_attr(it);
}

// Prints after `keyword` what output_attr left out of the lists before it.
static void output_led_attrs(FILE *f, VirtualMachine *vm, Token *lists,
                             Token *keyword) {
    for (Token *t = lists; t != keyword; t = t->next) {
        Token *close = find_c23_attr_close(t);
        if (!close)
            continue;
        AttrItem it;
        for (Token *cur = t->next->next; next_attr_item(&cur, close, &it);) {
            if (!attr_follows_keyword(vm, &it))
                continue;
            fputs(" __attribute__((", f);
            cc_print_token_run(f, it.name, it.end);
            fputs("))", f);
        }
        t = close->next;
    }
}

// Each attribute prints in its home spelling whatever it was written in:
// cccc attributes are dropped, standard ones follow --std, the rest print as
// `__attribute__`. An unknown name in a vendor namespace, or a known one
// written in a namespace it lacks, is kept as written.
static AttrOut classify_attr(VirtualMachine *vm, const AttrItem *it,
                             bool bracketed) {
    char name[128] = "";
    copy_attr_name(it->name, name, sizeof(name));

    const AttrDef *known = lookup_attr(name, strlen(name));
    // A handled attribute stays as written; no older spelling has a namespace.
    if (vm && bracketed && cc_region_attr(vm, it->ns, it->name, NULL))
        return (AttrOut){OUT_DROP, it->ns};
    if (vm && bracketed && find_attribute_macro(vm, it->ns, it->name)) {
        bool keep = !equal(it->ns, "cccc") && vm->compiler.c_std >= CCCC_STD_C23;
        return (AttrOut){keep ? OUT_C23 : OUT_DROP, it->ns};
    }
    if (known && bracketed &&
        !attr_in_ns(known, it->ns ? it->ns->loc : NULL,
                    it->ns ? (size_t)it->ns->len : 0))
        return (AttrOut){attr_ns_is(it->ns, "cccc") ? OUT_DROP : OUT_C23,
                         it->ns};
    // The uses stay in the output, so their definition does too.
    if (known && (known->flags & ATTR_OUT_KEEP))
        return (AttrOut){OUT_C23, it->ns};
    int home = attr_output_home(name, strlen(name));
    if (known && (known->flags & ATTR_OUT_GNU_VENDOR) &&
        !attr_ns_is(it->ns, "cccc") &&
        attr_is_vendor_spelling(bracketed, it->ns ? it->ns->loc : NULL,
                                it->ns ? (size_t)it->ns->len : 0))
        home = ATTR_GNU;
    bool foreign = false;
    if (home < 0) {
        if (attr_ns_is(it->ns, "cccc"))
            home = ATTR_CCCC;
        else if (!it->ns || attr_ns_is(it->ns, "gnu"))
            home = ATTR_GNU;
        else
            foreign = true;
    }

    if (home == ATTR_CCCC && !foreign)
        return (AttrOut){OUT_DROP};
    if (foreign)
        return (AttrOut){OUT_C23, it->ns};
    if (home == ATTR_STD) {
        if (vm && vm->compiler.c_std >= CCCC_STD_C23)
            return (AttrOut){OUT_C23};
        if (known->flags & ATTR_OUT_NO_GNU)
            return (AttrOut){OUT_DROP};
        return (AttrOut){OUT_GNU, NULL, known->gnu_name};
    }
    return (AttrOut){OUT_GNU};
}

static void open_attr_group(FILE *f, AttrOutKind kind) {
    fputs(kind == OUT_C23 ? "[[" : "__attribute__((", f);
}

static void close_attr_group(FILE *f, AttrOutKind kind) {
    fputs(kind == OUT_C23 ? "]]" : "))", f);
}

// `a [[x]] [3]`, `f [[x]] (int)`: only `[[...]]` may stand between a
// declarator's name or dimension and its suffix.
static bool attr_before_suffix(Token *prev, Token *close) {
    if (!prev || (prev->kind != TK_IDENT && !equal(prev, "]")))
        return false;
    Token *next = close->next->next;
    while (token_is_c23_attr_start(next) && (close = find_c23_attr_close(next)))
        next = close->next->next;
    return equal(next, "[") || equal(next, "(");
}

// `ends_type`: the attributes follow the `}` of a struct, union or enum.
static bool output_attr(FILE *f, VirtualMachine *vm, Token *prev,
                        Token **tok_ptr, bool leads, bool ends_type) {
    Token *tok = *tok_ptr;
    bool   c23 = token_is_c23_attr_start(tok);
    bool   gnu = token_is_gnu_attr_start(tok);
    if (!c23 && !gnu)
        return false;

    Token *payload = c23 ? tok->next->next : tok->next->next->next;
    Token *close   = c23 ? find_c23_attr_close(tok) : find_gnu_attr_close(tok);
    if (!close)
        return false;

    bool brackets_only = c23 && attr_before_suffix(prev, close);

    // One group per spelling, [[...]] first: gcc rejects it after
    // __attribute__.
    static const AttrOutKind order[] = {OUT_C23, OUT_GNU};
    bool                     any     = false;
    for (int k = 0; k < 2; k++) {
        bool     open = false;
        AttrItem it;
        for (Token *cur = payload; next_attr_item(&cur, close, &it);) {
            if (leads && attr_follows_keyword(vm, &it))
                continue;
            // Ignored there, unlike `__attribute__`.
            if (c23 && ends_type && attr_ns_is(it.ns, "gnu") &&
                is_layout_attr(&it))
                continue;
            AttrOut out = classify_attr(vm, &it, c23);
            if (out.kind != order[k])
                continue;
            if (!open) {
                if (any)
                    fputc(' ', f);
                open_attr_group(f, brackets_only ? OUT_C23 : out.kind);
                open = any = true;
            } else {
                fputs(", ", f);
            }
            if (out.kind == OUT_C23 && out.ns)
                fprintf(f, "%.*s::", out.ns->len, out.ns->loc);
            else if (out.kind == OUT_GNU && brackets_only)
                fputs("gnu::", f);
            if (out.rename)
                fputs(out.rename, f);
            else
                cc_print_token_run(f, it.name, it.end);
        }
        if (open)
            close_attr_group(f, brackets_only ? OUT_C23 : order[k]);
    }

    *tok_ptr = close->next->next;
    return true;
}

// Prints the tokens from `t` up to the EOF, as source.
static void output_tokens(FILE *f, VirtualMachine *vm, Token *t,
                          int *at_bol_io) {
    int    at_bol = *at_bol_io;
    Token *prev   = NULL;
    Token *before_attrs = NULL; // what a run of attributes follows
    Token *led = NULL, *keyword = NULL; // a definition and its leading lists
    bool  *of_type = NULL; // for each open brace, whether it holds a type's body
    int    depth = 0, capacity = 0;
    bool   opens_type = false, ends_type = false;
    for (; t && t->kind != TK_EOF;) {
        // An operator bound to a comptime function, which is not printed.
        if (cc_is_operator_bind(t)) {
            while (t->kind != TK_EOF && !equal(t, ";"))
                t = t->next;
            t = t->next;
            continue;
        }

        // Handle line breaks
        if (at_bol && !t->at_bol) {
            // Continue on same line
        } else if (t->at_bol && !at_bol) {
            fprintf(f, "\n");
        }
        at_bol = t->at_bol;

        if (t->kind == TK_PRAGMA) {
            fprintf(f, "#pragma %s\n", tok_lit(t)->str);
            at_bol = 1;
            prev   = t;
            t      = t->next;
            continue;
        }

        // Handle spacing
        // A bare quote after a name would lex back as a reader call.
        bool fuses = t->kind == TK_RAW && !tok_lit(t)->name_len && prev &&
                     prev->kind == TK_IDENT;
        if ((t->has_space || fuses) && !at_bol)
            fprintf(f, " ");

        if (token_is_c23_attr_start(t) && !keyword) {
            Token *close = find_c23_attr_close(t);
            keyword      = close ? led_definition(close->next->next) : NULL;
            led          = t;
        }
        if (output_attr(f, vm, prev ? prev : before_attrs, &t, keyword,
                        ends_type)) {
            if (prev)
                before_attrs = prev;
            prev   = NULL;
            at_bol = 0;
            continue;
        }

        // Output token based on kind
        switch (t->kind) {
            case TK_IDENT:
                fprintf(f, "%.*s", t->len, t->loc);
                break;
            case TK_PP_NUM:
                fprintf(f, "%.*s", t->len, t->loc);
                break;

            case TK_NUM:
                // For numeric literals, output the original text
                if (tok_lit(t)->ty && is_flonum(tok_lit(t)->ty)) {
                    fprintf(f, "%.*s", t->len, t->loc);
                } else {
                    fprintf(f, "%.*s", t->len, t->loc);
                }
                break;

            case TK_STR:
                // String literals: output with quotes
                fprintf(f, "%.*s", t->len, t->loc);
                break;

            case TK_KEYWORD:
                fprintf(f, "%.*s", t->len, t->loc);
                break;

            case TK_RAW:
                // Every merged piece, as written.
                if (tok_lit(t)->body)
                    fputs("#pragma cccc reader ", f);
                fprintf(f, "%.*s", t->len, t->loc);
                for (Token *p = tok_lit(t)->pieces; p; p = p->next)
                    fprintf(f, "%c%.*s", p->at_bol ? '\n' : ' ', p->len,
                            p->loc);
                break;

            case TK_EOF:
                break;

            default:
                // For all other tokens (operators, punctuation, etc.)
                fprintf(f, "%.*s", t->len, t->loc);
                break;
        }

        if (t == keyword) {
            output_led_attrs(f, vm, led, keyword);
            keyword = NULL;
        }
        ends_type = false;
        if (is_tag_keyword(t) && led_definition(t)) {
            opens_type = true;
        } else if (equal(t, "{")) {
            if (depth == capacity) {
                capacity = capacity ? capacity * 2 : 64;
                of_type  = realloc(of_type, (size_t)capacity * sizeof(*of_type));
                if (!of_type)
                    error("out of memory");
            }
            of_type[depth++] = opens_type;
            opens_type       = false;
        } else if (equal(t, "}") && depth) {
            ends_type = of_type[--depth];
        }
        at_bol = 0;
        prev   = t;
        t      = t->next;
    }
    free(of_type);
    *at_bol_io = at_bol;
}

// Output preprocessed tokens as source code (for -E flag)
void cc_output_preprocessed(FILE *f, VirtualMachine *vm, Token *tok) {
    if (!f || !tok)
        return;
    tok = cc_drop_emit_markers(tok);

    // Re-emit any libraries queued via #pragma cccc link() using CCCC's own
    // spelling (resolved: emit the round-tripping form rather than
    // "#pragma comment(lib, ...)"). That prior spelling wasn't an alternate
    // input syntax either -- handle_pragma_body (src/core/preprocess.c) has no
    // `comment` branch, so it's silently ignored on input and never reaches
    // pragma_link_libs. "#pragma cccc link(...)" IS parsed back on input by
    // the same handler, so re-feeding this -E output to cccc preserves the
    // library requirement instead of dropping it. This block re-emits the
    // queue, consumed during preprocessing so it doesn't appear in the token
    // stream, before the token output.
    if (vm) {
        for (int i = 0; i < vm->compiler.pragma_link_libs.len; i++)
            fprintf(f, "#pragma cccc link(\"%s\")\n",
                    vm->compiler.pragma_link_libs.data[i]);
        if (vm->compiler.pragma_link_libs.len > 0)
            fprintf(f, "\n");
    }

    int at_bol = 1;
    output_tokens(f, vm, tok, &at_bol);
    fprintf(f, "\n");
}

// Error collection helper functions

bool cc_has_errors(VirtualMachine *vm) {
    return vm && vm->error_count > 0;
}

void cc_clear_errors(VirtualMachine *vm) {
    if (!vm)
        return;

    vm->errors        = NULL;
    vm->errors_tail   = NULL;
    vm->error_count   = 0;
    vm->warning_count = 0;
    vm->error_message = NULL;
}

int cc_diagnostic_count(VirtualMachine *vm) {
    int n = 0;
    for (CompileError *e = vm ? vm->errors : NULL; e; e = e->next)
        n++;
    return n;
}

bool cc_get_diagnostic(VirtualMachine *vm, int index, CcDiagnostic *out) {
    CompileError *e = vm && index >= 0 ? vm->errors : NULL;
    while (e && index--)
        e = e->next;
    if (!e || !out)
        return false;
    *out = (CcDiagnostic){.message  = e->text ? e->text : e->message,
                          .file     = e->filename,
                          .line     = e->line_no,
                          .column   = e->col_no,
                          .severity = e->severity};
    return true;
}

void cc_print_all_errors(VirtualMachine *vm) {
    if (!vm || !vm->errors)
        return;

    // Print all collected errors and warnings
    CompileError *err         = vm->errors;
    int           error_num   = 0;
    int           warning_num = 0;

    for (; err; err = err->next) {
        char  *text = NULL;
        size_t size = 0;
        FILE  *out  = open_memstream(&text, &size);
        fputs(err->message, out);
        // expansion-backtrace notes, innermost first; not counted in
        // the error/warning tally below.
        for (CompileError *note = err->notes; note; note = note->next)
            fputs(note->message, out);
        fclose(out);
        if (err->severity == 0) {
            fputs(text, stderr);
            error_num++;
        } else if (cc_print_warning(vm, text)) {
            warning_num++;
        }
        free(text);
    }

    // Print summary (suppressed in JSON mode)
    if (!vm->compiler.diagnostic_json && (error_num > 0 || warning_num > 0)) {
        fprintf(stderr, "\n");
        if (error_num > 0 && warning_num > 0) {
            fprintf(stderr, "%d error%s and %d warning%s generated.\n",
                    error_num, error_num == 1 ? "" : "s", warning_num,
                    warning_num == 1 ? "" : "s");
        } else if (error_num > 0) {
            fprintf(stderr, "%d error%s generated.\n", error_num,
                    error_num == 1 ? "" : "s");
        } else {
            fprintf(stderr, "%d warning%s generated.\n", warning_num,
                    warning_num == 1 ? "" : "s");
        }
    }
}
