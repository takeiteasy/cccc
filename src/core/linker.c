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

#include "bytecode.h"
#include <setjmp.h>
#include "lang.h"
#include "vm_runtime.h"
#include "host.h"
#include "ast_walk.h"

static Token *must_tokenize_file(VirtualMachine *vm, char *path) {
    Token *tok = tokenize_file(vm, path, true);
    if (!tok)
        error("%s: %s", path, strerror(errno));
    return tok;
}

static Token *append_tokens(Token *tok1, Token *tok2) {
    if (!tok1 || tok1->kind == TK_EOF)
        return tok2;

    Token *t = tok1;
    while (t->next->kind != TK_EOF)
        t = t->next;
    t->next = tok2;
    return tok1;
}

// Forced includes, then `input`, then the preprocessor.
static Token *preprocess_input(VirtualMachine *vm, Token *input) {
    Token *tok = NULL;
    for (int i = 0; i < vm->compiler.forced_includes_count; i++)
        tok = append_tokens(tok, tokenize_string(vm, CCCC_PRELUDE_FILE,
                                                 vm->compiler.forced_includes[i]));
    if (!vm->compiler.primary_file && input)
        vm->compiler.primary_file = input->file;
    tok = append_tokens(tok, input);
    if (vm->compiler.skip_preprocess) {
        cc_finish_pp_tokens(vm, tok);
    } else {
        vm->compiler.pp_records_syntax = true;
        tok = preprocess(vm, tok);
        vm->compiler.pp_records_syntax = false;
    }
    cc_warn_line_comments(vm);
    return tok;
}

static Token *preprocess_file(VirtualMachine *vm, const char *path) {
    HashMap *outer_deps = cc_deps_begin(vm, path);
    char     real[PATH_MAX];
    if (vm->compiler.comptime.cur_input >= 0 && realpath(path, real))
        hashmap_put(&vm->compiler.deps.tu_inputs, real,
                    (void *)(intptr_t)(vm->compiler.comptime.cur_input + 1));
    Token *tok = preprocess_input(vm, must_tokenize_file(vm, (char *)path));
    cc_deps_install(vm, path, outer_deps);
    return tok;
}

typedef struct {
    VirtualMachine *vm;
    const char     *path;
    Token          *tok;
} PreprocessJob;

static void preprocess_job(void *p) {
    PreprocessJob *j = p;
    j->tok           = preprocess_file(j->vm, j->path);
}

Token *cc_preprocess(VirtualMachine *vm, const char *path) {
    PreprocessJob job = {vm, path, NULL};
    cc_on_large_stack(vm, preprocess_job, &job);
    return job.tok;
}

typedef struct {
    VirtualMachine *vm;
    const char     *name;
    const char     *source;
    Token          *tok;
} PreprocessStringJob;

static void preprocess_string_job(void *p) {
    PreprocessStringJob *j = p;
    j->tok = preprocess_input(j->vm, tokenize_string(j->vm, j->name, j->source));
}

typedef struct {
    VirtualMachine *vm;
    Token          *tok;
    Obj            *prog;
} ParseJob;

static void parse_job(void *p) {
    ParseJob *j = p;
    j->prog     = parse(j->vm, j->tok);
}

Obj *cc_parse(VirtualMachine *vm, Token *tok) {
    ParseJob job = {vm, tok, NULL};
    cc_on_large_stack(vm, parse_job, &job);
    return job.prog;
}

void cc_print_tokens(Token *tok) {
    FILE *out  = stdout;

    int   line = 1;
    for (; tok->kind != TK_EOF; tok = tok->next) {
        if (line > 1 && tok->at_bol)
            fprintf(out, "\n");
        if (tok->has_space && !tok->at_bol)
            fprintf(out, " ");
        fprintf(out, "%.*s", tok->len, tok->loc);
        line++;
    }
    fprintf(out, "\n");
}

static bool decl_written_in_input(VirtualMachine *vm, Obj *obj) {
    return obj->is_function && obj->tok && obj->tok->file &&
           cc_file_is_command_line_input(vm, obj->tok->file->name);
}

// Whether two generated definitions come from one attribute use, as when a
// header's derived struct reaches two inputs.
static bool same_attr_origin(VirtualMachine *vm, Obj *a, Obj *b) {
    Token *ta = obj_fn(a)->attr_origin, *tb = obj_fn(b)->attr_origin;
    return ta && tb && ta->file && tb->file && ta->line_no == tb->line_no &&
           !strcmp(cc_canonical_path_key(vm, ta->file->name),
                   cc_canonical_path_key(vm, tb->file->name));
}

// A generated definition has no token of its own: the call that made it is the
// place to report.
static void link_error_obj(VirtualMachine *vm, const Obj *obj, char *fmt) {
    Token *at = obj->tok ? obj->tok : obj_fn(obj)->gen_site;
    if (at)
        error_tok(vm, at, fmt, obj->name);
    error(fmt, obj->name);
}

typedef struct {
    HashMap targets; // alias name -> target Obj
} Aliases;

static Obj *alias_target_of(Aliases *aliases, const Obj *obj) {
    if (!obj || obj->is_local)
        return NULL;
    return hashmap_get(&aliases->targets, obj->name);
}

static void retarget_alias_use(Node *node, void *ctx) {
    if (node->kind != ND_VAR)
        return;
    Obj *target = alias_target_of(ctx, node->var);
    if (target)
        node->var = target;
}

static bool same_file(const Obj *a, const Obj *b) {
    return a->tok && b->tok && a->tok->file == b->tok->file;
}

// A static in the alias's own file, else the external symbol.
static Obj *find_alias_target(Obj *prog, const Obj *alias, const char *name) {
    Obj *external = NULL;
    for (Obj *obj = prog; obj; obj = obj->next) {
        if (strcmp(obj->name, name))
            continue;
        if (obj->is_static && same_file(obj, alias))
            return obj;
        if (!obj->is_static && !external)
            external = obj;
    }
    return external;
}

static bool is_defined(const Obj *obj) {
    return obj->is_function ? obj_fn(obj)->body != NULL
                            : obj->is_definition || obj->init_data;
}

Obj *cc_resolve_aliases(VirtualMachine *vm, Obj *prog) {
    Aliases aliases = {0};
    bool    any     = false;
    for (Obj *obj = prog; obj; obj = obj->next) {
        const char *name = obj_attr(obj)->alias_target;
        if (!name)
            continue;
        if (obj->init_data || (obj->is_function && obj_fn(obj)->body))
            error_tok(vm, obj->tok, "'%s' is both defined and an alias",
                      obj->name);
        // Follow an alias of an alias.
        Obj *target = find_alias_target(prog, obj, name);
        for (int hops = 0; target && obj_attr(target)->alias_target; hops++) {
            if (target == obj || hops > 64)
                error_tok(vm, obj->tok, "alias '%s' refers to itself",
                          obj->name);
            target = find_alias_target(prog, target,
                                       obj_attr(target)->alias_target);
        }
        if (!target || !is_defined(target))
            error_tok(vm, obj->tok, "alias '%s' of undefined symbol '%s'",
                      obj->name, name);
        if (target->is_function != obj->is_function ||
            !is_compatible(target->ty, obj->ty))
            error_tok(vm, obj->tok, "alias '%s' and '%s' have different types",
                      obj->name, target->name);
        target->is_live  = true;
        target->is_root  = true;
        target->is_used  = true;
        hashmap_put(&aliases.targets, obj->name, target);
        any = true;
    }
    if (!any)
        return prog;

    Obj *head = NULL, **tail = &head;
    for (Obj *obj = prog, *next; obj; obj = next) {
        next = obj->next;
        if (alias_target_of(&aliases, obj))
            continue;
        if (obj->is_function && obj_fn(obj)->body)
            serialize_ast_walk(obj_fn(obj)->body, retarget_alias_use, &aliases);
        for (Relocation *rel = obj->is_function ? NULL : obj_init(obj)->rel;
             rel; rel = rel->next) {
            Obj *target =
                rel->label ? hashmap_get(&aliases.targets, *rel->label) : NULL;
            if (target)
                rel->label = &target->name;
        }
        *tail = obj;
        tail  = &obj->next;
    }
    *tail = NULL;
    hashmap_deinit(&aliases.targets);
    return head;
}

// Points the relocations of one file at the definitions of its own statics: a
// label can name an earlier declaration, and once the files are merged the
// name alone could mean another file's static.
static void bind_static_labels(Obj *prog) {
    HashMap statics = {0};
    for (Obj *obj = prog; obj; obj = obj->next)
        if (obj->is_static && (is_defined(obj) || obj->is_tentative) &&
            !hashmap_get(&statics, obj->name))
            hashmap_put_borrowed(&statics, obj->name, obj);
    for (Obj *var = prog; statics.used && var; var = var->next) {
        if (var->is_function)
            continue;
        for (Relocation *rel = obj_init(var)->rel; rel; rel = rel->next) {
            Obj *target =
                rel->label ? hashmap_get(&statics, *rel->label) : NULL;
            if (target)
                rel->label = &target->name;
        }
    }
    hashmap_deinit_borrowed(&statics);
}

static bool body_written_in_input(VirtualMachine *vm, Obj *fn) {
    Token *site = obj_fn(fn)->body->tok;
    while (site && site->origin)
        site = site->origin;
    return site && site->file &&
           cc_file_is_command_line_input(vm, site->file->name);
}

// A GNU inline-only body serves its own file. Where the library has a function
// of that name, which the other files call, it is made static; a definition in
// the program replaces it instead.
static void keep_library_names(VirtualMachine *vm, Obj **progs, int count) {
    HashMap defined = {0};
    for (int i = 0; i < count; i++)
        cc_external_definitions(&defined, progs[i]);
    for (int i = 0; i < count; i++)
        for (Obj *fn = progs[i]; fn; fn = fn->next)
            if (fn->is_function && fn->is_gnu_inline && obj_fn(fn)->body &&
                body_written_in_input(vm, fn) &&
                !hashmap_get(&defined, fn->name) && cc_libc_has(fn->name)) {
                fn->is_static     = true;
                fn->is_gnu_inline = false;
                fn->tok           = obj_fn(fn)->body->tok; // not a header's
            }
    hashmap_deinit_borrowed(&defined);
}

static Obj *link_progs(VirtualMachine *vm, Obj **progs, int count) {
    if (!vm || !progs || count <= 0)
        error("cc_link_progs: invalid arguments");
    if (count == 1)
        return cc_resolve_aliases(vm, progs[0]);

    keep_library_names(vm, progs, count);
    for (int i = 0; i < count; i++)
        bind_static_labels(progs[i]);

    // Store progs for later offset propagation
    vm->compiler.link_prog_count = count;
    vm->compiler.link_progs      = malloc(sizeof(Obj *) * count);
    for (int i = 0; i < count; i++) {
        vm->compiler.link_progs[i] = progs[i];
    }

    // cc_link_progs runs twice on the --ffi-decls path (main.c calls
    // it once to gather FFI signatures, then again for the real build) --
    // reset the alias count (not free: the array itself is reused/grown by
    // realloc below) so a second run doesn't append onto stale entries from
    // the first.
    vm->compiler.global_aliases_count = 0;

    // Build a hashmap to detect duplicate external-linkage symbols.
    // Internal-linkage objects are file-local and must not be canonicalized by
    // name across translation units.
    HashMap symbol_map = {0};
    // First pass: collect all symbols, preferring definitions
    for (int i = 0; i < count; i++) {
        for (Obj *obj = progs[i]; obj; obj = obj->next) {
            if (obj->is_static)
                continue;

            Obj *existing   = hashmap_get(&symbol_map, obj->name);

            bool obj_is_def = obj->is_definition ||
                              (obj->is_function && obj_fn(obj)->body) ||
                              (!obj->is_function && obj->init_data);

            if (!existing) {
                // New symbol, add it
                hashmap_put(&symbol_map, obj->name, obj);
            } else {
                // Symbol already exists - handle conflicts
                bool existing_is_def =
                    existing->is_definition ||
                    (existing->is_function && obj_fn(existing)->body) ||
                    (!existing->is_function && existing->init_data);

                bool both_def = obj_is_def && existing_is_def;
                if (both_def && same_attr_origin(vm, obj, existing)) {
                    // One copy per program, however many inputs derived it.
                } else if (both_def && obj->is_weak) {
                    // The first definition stays, weak or strong.
                } else if (both_def && existing->is_weak) {
                    hashmap_put(&symbol_map, obj->name, obj);
                } else if (both_def && obj->is_function && obj->is_gnu_inline &&
                           existing->is_function) {
                    // A GNU inline-only body yields to a real definition,
                    // and a second copy of the same body (one per TU that
                    // includes the header) is dropped silently.
                } else if (both_def && existing->is_function &&
                           existing->is_gnu_inline) {
                    hashmap_put(&symbol_map, obj->name, obj);
                } else if (both_def) {
                    // Both are definitions - error
                    link_error_obj(vm, obj, "redefinition of '%s'");
                } else if (obj_is_def) {
                    // New one is definition, replace declaration
                    hashmap_put(&symbol_map, obj->name, obj);
                    // Copy definition's properties to the declaration for AST
                    // node references
                    existing->is_definition = obj->is_definition;
                    existing->init_data     = obj->init_data;
                    obj_set_rel(vm, existing, obj_init(obj)->rel);
                    existing->ty            = obj->ty;
                } else if (existing_is_def) {
                    // Existing is definition, copy its properties to this
                    // declaration
                    obj->is_definition = existing->is_definition;
                    obj->init_data     = existing->init_data;
                    obj_set_rel(vm, obj, obj_init(existing)->rel);
                    obj->ty            = existing->ty;
                }
                // Otherwise both are declarations, keep the first one, but
                // let a prototype written in an input file be its canonical
                // token: the serializer drops a bodyless declaration it
                // believes a replayed header supplies, and the first TU's
                // header (e.g. under _GNU_SOURCE) may not be the host's.
                else if (decl_written_in_input(vm, obj) &&
                         !decl_written_in_input(vm, existing))
                    existing->tok = obj->tok;
            }
        }
    }

    // Second pass: build the merged linked list and propagate definition info
    Obj *merged = NULL;
    Obj *tail   = NULL;
    for (int i = 0; i < count; i++) {
        for (Obj *obj = progs[i]; obj;) {
            // Save next pointer before potentially modifying obj
            Obj *next_obj = obj->next;

            Obj *canonical =
                obj->is_static ? obj : hashmap_get(&symbol_map, obj->name);

            // If this is not the canonical version, update it to reference the
            // canonical one
            if (canonical && canonical != obj) {
                // This is a declaration - copy properties from the definition
                // Note: offset will be set during codegen for the canonical
                // object For now, we mark this object to point to the canonical
                // one
                obj->is_definition = canonical->is_definition;
                obj->init_data     = canonical->init_data;
                obj_set_rel(vm, obj, obj_init(canonical)->rel);
                obj->ty            = canonical->ty;

                // this non-canonical Obj is dropped from the merged
                // list below and never reaches gen()'s data-segment
                // allocation loop, so it would otherwise keep whatever
                // offset it had at creation (0, since codegen never ran) --
                // any reference compiled against it (gen_addr bakes
                // var->offset in as an immediate) would silently read/write
                // data-segment offset 0 instead of the canonical global's
                // real slot. Record the pair here; gen() copies
                // canonical->offset onto every alias right after the
                // allocation loop runs. Functions are called by name
                // (CALL patched by call_patches), not by baked-in offset,
                // so they need no such propagation.
                if (!obj->is_function) {
                    if (vm->compiler.global_aliases_count ==
                        vm->compiler.global_aliases_cap) {
                        vm->compiler.global_aliases_cap =
                            vm->compiler.global_aliases_cap
                                ? vm->compiler.global_aliases_cap * 2
                                : 8;
                        vm->compiler.global_aliases =
                            realloc(vm->compiler.global_aliases,
                                    sizeof(*vm->compiler.global_aliases) *
                                        vm->compiler.global_aliases_cap);
                    }
                    vm->compiler
                        .global_aliases[vm->compiler.global_aliases_count]
                        .alias = obj;
                    vm->compiler
                        .global_aliases[vm->compiler.global_aliases_count]
                        .canonical = canonical;
                    vm->compiler.global_aliases_count++;
                }

                // unlike the offset propagation above, is_used/
                // is_maybe_unused/is_deprecated need to reach the canonical
                // Obj for *every* alias, function or not -- each TU parses
                // its own copy of a shared prototype (e.g. a bundled
                // header's `extern FILE *__cccc_stderr(void);`, reached
                // through every TU that includes <stdio.h>) as its own
                // distinct Obj, and only the alias actually called within
                // that TU's own body has is_used set. A function alias used
                // to fall outside this block entirely (scoped to
                // `!obj->is_function` purely for the offset-propagation
                // reason above, which has nothing to do with is_used) --
                // the canonical Obj kept whatever is_used it started with,
                // silently losing every other TU's usage. This is what let
                // a native build's own accessor-shim gating (native_accessor_
                // shims, src/core/serialize_shims.c, matched by checking
                // obj->is_used on the merged program's canonical Obj) skip
                // emitting `__cccc_stdout`/`__cccc_stderr` whenever the only
                // call site lived in a non-primary TU -- "use of undeclared
                // identifier '__cccc_stderr'" from the host compiler with no
                // cccc-side diagnostic at all.
                // A GNU inline-only body serves its own file.
                obj->is_defined_elsewhere = canonical->is_function &&
                                            obj_fn(canonical)->body &&
                                            !canonical->is_gnu_inline;
                canonical->is_live         |= obj->is_live;
                canonical->is_used         |= obj->is_used;
                canonical->is_maybe_unused |= obj->is_maybe_unused;
                canonical->is_deprecated   |= obj->is_deprecated;
            }

            // Only add canonical objects to the merged list
            if (canonical == obj) {
                // Clear the next pointer to avoid dangling references
                obj->next = NULL;

                if (!merged) {
                    merged = obj;
                    tail   = obj;
                } else {
                    tail->next = obj;
                    tail       = obj;
                }
            }

            obj = next_obj; // Move to next using saved pointer
        }
    }

    hashmap_deinit(&symbol_map);
    return cc_resolve_aliases(vm, merged);
}

typedef struct {
    VirtualMachine *vm;
    Obj           **progs;
    int             count;
    Obj            *merged;
} LinkJob;

static void link_job(void *p) {
    LinkJob *j = p;
    j->merged  = link_progs(j->vm, j->progs, j->count);
}

Obj *cc_link_progs(VirtualMachine *vm, Obj **progs, int count) {
    if (!vm || !progs || count <= 0)
        error("cc_link_progs: invalid arguments");
    LinkJob job = {vm, progs, count, NULL};
    cc_on_large_stack(vm, link_job, &job);
    return job.merged;
}

typedef Token *(*Preprocess)(VirtualMachine *, const void *, const void *);

static int compile_source(VirtualMachine *vm, Preprocess preprocess,
                          const void *a, const void *b) {
    // With the comptime engine, the first source is an addition too: to an
    // empty program.
    if (vm->has_program || vm->comptime_hooks) {
        if (!vm->has_program)
            cc_begin_program(vm);
        cc_compile_more(vm, preprocess, a, b);
        if (cc_has_errors(vm))
            return -1;
        vm->has_program = true;
        return 0;
    }
    Token *tok = preprocess(vm, a, b);
    if (cc_has_errors(vm))
        return -1;
    Obj *prog = cc_parse(vm, cc_drop_emit_markers(tok));
    if (cc_has_errors(vm))
        return -1;
    cc_link_program(vm, prog);
    cc_compile(vm, prog);
    if (cc_has_errors(vm))
        return -1;
    cc_patch_cdata_relocs(vm);
    vm->has_program = true;
    return 0;
}

int cc_guard_errors(VirtualMachine *vm, int (*fn)(VirtualMachine *, void *),
                    void *arg) {
    if (vm->error_jmp_buf)
        return fn(vm, arg);
    cc_clear_errors(vm);
    jmp_buf                  jb;
    VirtualMachine *volatile saved_embed   = cc_embed_vm;
    volatile bool            saved_collect = vm->collect_errors;
    volatile int             rc            = -1;
    vm->collect_errors                     = true;
    if (setjmp(jb) == 0) {
        vm->error_jmp_buf = &jb;
        cc_embed_vm       = vm;
        if (vm->compile_failed)
            error_vm(vm, "an earlier compile into this VM failed");
        rc = fn(vm, arg);
    }
    vm->error_jmp_buf  = NULL;
    cc_embed_vm        = saved_embed;
    vm->collect_errors = saved_collect;
    return rc;
}

typedef struct {
    Preprocess  preprocess;
    const void *a, *b;
} CompileJob;

static int compile_job(VirtualMachine *vm, void *arg) {
    CompileJob *job = arg;
    if (vm->compiler.native_output) {
        if (vm->has_program)
            error_vm(vm, "a program for native output has one source");
        // The serializer replays the directives of the input files.
        hashmap_put_borrowed(&vm->compiler.command_line_inputs,
                             arena_strdup(vm, job->a), (void *)1);
    }
    return compile_source(vm, job->preprocess, job->a, job->b);
}

static int compile_caught(VirtualMachine *vm, Preprocess preprocess,
                          const void *a, const void *b) {
    CompileJob job   = {preprocess, a, b};
    bool       outer = vm->error_jmp_buf;
    int        rc    = cc_guard_errors(vm, compile_job, &job);
    if (!outer)
        vm->compile_failed = !vm->has_program;
    return rc;
}

static int compile_guarded(VirtualMachine *vm, Preprocess preprocess,
                           const void *a, const void *b) {
    cc_forget_declarations(vm);
    // Guest threads can outlive the call that started them.
    if (!vm->has_program)
        return compile_caught(vm, preprocess, a, b);
    CcHostEntry  host  = cccc_host_enter(vm);
    CcOuterFault fault = cccc_outer_fault_save(vm);
    int          rc    = compile_caught(vm, preprocess, a, b);
    if (host.call || !host.main)
        cccc_outer_fault_restore(vm, fault);
    cccc_host_leave(vm, host);
    return rc;
}

// The caller's names may not outlive the call, and tokens keep them.
static Token *preprocess_path(VirtualMachine *vm, const void *path,
                              const void *unused) {
    (void)unused;
    return cc_preprocess(vm, arena_strdup(vm, path));
}

static Token *preprocess_source(VirtualMachine *vm, const void *name,
                                const void *source) {
    PreprocessStringJob job = {vm, arena_strdup(vm, name), source, NULL};
    cc_on_large_stack(vm, preprocess_string_job, &job);
    return job.tok;
}

int cc_compile_file(VirtualMachine *vm, const char *path) {
    return compile_guarded(vm, preprocess_path, path, NULL);
}

int cc_compile_string(VirtualMachine *vm, const char *name,
                      const char *source) {
    return compile_guarded(vm, preprocess_source, name, source);
}
