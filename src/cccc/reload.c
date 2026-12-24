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

// Reloading a source file into a running session: cc_debug_reload.
//
// The file is preprocessed and parsed into a file scope of its own, then each
// new definition is matched to the live one it replaces. A changed function
// becomes a hot-reload redefinition (Obj.reload_of); an unchanged function or
// a kept global is not compiled again (Obj.reuse_of). Every check runs before
// code is generated, and the new code is linked in one step, so a failed
// reload leaves the session as it was. A changed function's calls to comptime
// functions are expanded against the session's retained comptime program. A
// file that changes or adds a comptime function or variable builds that program
// again first (cc_comptime_reload), and the file's functions that call
// comptime code are expanded again. Its file-scope comptime calls run again
// (cc_run_file_scope_calls) and what they generate is matched like the file's
// own definitions.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "debug.h"
#include "tooling.h"
#include "tooling.h"
#include "parse_internal.h"
#include "watch.h"

#include <limits.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

typedef struct {
    int changed, unchanged, added, removed;
} ReloadStats;

// The live declarations this reload turned into definitions.
typedef struct {
    CcSavedGlobal *v;
    int            n, cap;
} Promoted;

static void promote_to_definition(VirtualMachine *vm, Promoted *pr, Obj *root,
                                  Obj *def) {
    if (pr->n == pr->cap) {
        pr->cap = pr->cap ? pr->cap * 2 : 4;
        pr->v   = realloc(pr->v, (size_t)pr->cap * sizeof *pr->v);
        if (!pr->v)
            error("out of memory for a reload");
    }
    pr->v[pr->n++] = (CcSavedGlobal){.obj   = root,
                                     .saved = *root,
                                     .attr  = *obj_attr(root),
                                     .init  = *obj_init(root)};
    if (root->storage_unsized)
        root->ty = def->ty;
    root->is_definition = true;
    root->is_tentative  = false;
    root->init_data     = def->init_data;
    obj_set_rel(vm, root, obj_init(def)->rel);
}

static void rollback_promoted(Promoted *pr) {
    for (int i = pr->n - 1; i >= 0; i--) {
        CcSavedGlobal *g = &pr->v[i];
        *g->obj          = g->saved;
        if (g->saved.ext_attr)
            *g->saved.ext_attr = g->attr;
        if (g->saved.ext_init)
            *g->saved.ext_init = g->init;
    }
    pr->n = 0;
}

static char *file_key(const File *f) {
    char buf[PATH_MAX];
    if (!f || !f->name)
        return NULL;
    return strdup(realpath(f->name, buf) ? buf : f->name);
}

// The file a file-scope Obj was written in, or whose comptime call made it.
static const File *obj_file(const Obj *o) {
    if (obj_fn(o)->gen_site)
        return obj_fn(o)->gen_site->file;
    if (obj_fn(o)->def_begin && obj_fn(o)->def_begin->file)
        return obj_fn(o)->def_begin->file;
    return o->tok ? o->tok->file : NULL;
}

static bool obj_in_file(const Obj *o, const char *key) {
    char *k = file_key(obj_file(o));
    bool  r = k && !strcmp(k, key);
    free(k);
    return r;
}

// A file-scope function or variable, as opposed to a block-scope static or a
// compiler-made helper.
static bool is_file_scope_obj(const Obj *o) {
    return o->name && o->name[0] != '.' && !obj_fn(o)->static_owner && !o->is_local &&
           !o->is_builtin_alloca;
}

static bool same_identity(const Obj *a, const Obj *b) {
    if (a->is_function != b->is_function || strcmp(a->name, b->name) ||
        a->is_static != b->is_static)
        return false;
    if (!a->is_static)
        return true;
    char *ka = file_key(obj_file(a));
    char *kb = file_key(obj_file(b));
    bool  r  = ka && kb && !strcmp(ka, kb);
    free(ka);
    free(kb);
    return r;
}

static bool is_defined(const Obj *o) {
    return o->is_function ? obj_fn(o)->body != NULL : o->is_definition;
}

// The newest live definition `nw` replaces, or a declaration of the same
// variable when there is no definition.
static Obj *find_old(Obj *globals, Obj *old_head, Obj *nw) {
    Obj *decl = NULL;
    for (Obj *o = old_head; o; o = o->next) {
        if (!is_file_scope_obj(o) || !same_identity(o, nw))
            continue;
        if (is_defined(o))
            return o;
        if (!decl)
            decl = o;
    }
    (void)globals;
    return decl;
}

static bool bodies_equal(const Obj *a, const Obj *b) {
    const Token *ta = obj_fn(a)->def_begin, *tb = obj_fn(b)->def_begin;
    if (!ta || !tb || !obj_fn(a)->def_end || !obj_fn(b)->def_end)
        return false;
    for (;; ta = ta->next, tb = tb->next) {
        if (ta->kind != tb->kind || ta->len != tb->len ||
            memcmp(ta->loc, tb->loc, (size_t)ta->len))
            return false;
        if (ta == obj_fn(a)->def_end || tb == obj_fn(b)->def_end)
            return ta == obj_fn(a)->def_end && tb == obj_fn(b)->def_end;
    }
}

static void reload_fail(VirtualMachine *vm, const char *fmt, const char *a,
                        const char *b) {
    char msg[512];
    snprintf(msg, sizeof(msg), fmt, a, b ? b : "");
    fprintf(stderr, "error: reload: %s\n", msg);
    (void)vm;
}

// Prints the diagnostics collected since `tail` and drops them from the list.
static void flush_errors(VirtualMachine *vm, CompileError *tail, int count) {
    CompileError *first = tail ? tail->next : vm->errors;
    for (CompileError *e = first; e; e = e->next) {
        fputs(e->message, stderr);
        for (CompileError *n = e->notes; n; n = n->next)
            fputs(n->message, stderr);
    }
    if (tail)
        tail->next = NULL;
    else
        vm->errors = NULL;
    vm->errors_tail = tail;
    vm->error_count = count;
}

// Names the first tag, typedef or enumerator the new file scope defines
// differently from the live one, or returns NULL.
static const char *changed_declaration(Scope *live, Scope *fresh,
                                       const char **kind) {
    for (TagScopeNode *t = fresh->tags; t; t = t->next) {
        for (Scope *sc = live; sc; sc = sc->next)
            for (TagScopeNode *o = sc->tags; o; o = o->next)
                if (o->name_len == t->name_len &&
                    !strncmp(o->name, t->name, (size_t)t->name_len)) {
                    if (!types_same_layout(o->ty, t->ty)) {
                        *kind = "type";
                        return strndup(t->name, (size_t)t->name_len);
                    }
                    goto next_tag;
                }
    next_tag:;
    }
    for (VarScopeNode *v = fresh->vars; v; v = v->next) {
        if (!v->type_def && !v->enum_ty)
            continue;
        for (Scope *sc = live; sc; sc = sc->next) {
            VarScope *o = scope_find_var(sc, v->name, v->name_len);
            if (!o)
                continue;
            bool differs =
                (v->type_def && o->type_def &&
                 !types_same_layout(o->type_def, v->type_def)) ||
                (v->enum_ty && o->enum_ty && o->enum_val != v->enum_val);
            if (differs) {
                *kind = v->type_def ? "typedef" : "enumerator";
                return strndup(v->name, (size_t)v->name_len);
            }
            break;
        }
    }
    return NULL;
}

// The definition a static function's declaration stands for, among the
// reloaded file's and then the live ones.
static Obj *static_definition(VirtualMachine *vm, Obj *old_head, Obj *decl) {
    for (Obj *o = vm->compiler.globals; o != old_head; o = o->next)
        if (is_file_scope_obj(o) && is_defined(o) && same_identity(o, decl))
            return o;
    Obj *old = find_old(vm->compiler.globals, old_head, decl);
    return old && is_defined(old) ? old : NULL;
}

// Pairs every new file-scope Obj with the live one it replaces. Returns false
// after printing why the reload is refused.
static bool match_objects(VirtualMachine *vm, Obj *old_head, ReloadStats *st,
                          Promoted *promoted, bool comptime_rebuilt) {
    for (Obj *nw = vm->compiler.globals; nw != old_head; nw = nw->next) {
        if (!is_file_scope_obj(nw))
            continue;
        Obj *old = find_old(vm->compiler.globals, old_head, nw);

        if (nw->is_function) {
            if (!obj_fn(nw)->body) {
                // A file-scope call that named a static function holds a
                // declaration, which no link step ties to the definition.
                if (nw->is_static && obj_fn(nw)->gen_site) {
                    Obj *def = static_definition(vm, old_head, nw);
                    if (def)
                        obj_fn_mut(vm, nw)->reuse_of = def;
                }
                continue;
            }
            if (!old || !obj_fn(old)->body) {
                st->added++;
                continue;
            }
            if (!types_same_layout(old->ty, nw->ty) ||
                old->is_inline != nw->is_inline) {
                reload_fail(vm, "'%s' changes its signature", nw->name, NULL);
                return false;
            }
            // A rebuilt comptime program can change what a call expands to, and
            // a generated function has no source to compare.
            bool stale =
                obj_fn(nw)->gen_site ||
                (comptime_rebuilt && obj_fn(nw)->def_begin &&
                 cc_find_comptime_call(vm, obj_fn(nw)->def_begin, obj_fn(nw)->def_end));
            if (bodies_equal(old, nw) && !stale) {
                obj_fn_mut(vm, nw)->reuse_of = old;
                st->unchanged++;
            } else {
                obj_fn_mut(vm, nw)->reload_of = reuse_root(old);
                st->changed++;
            }
            continue;
        }

        if (!old) {
            if (nw->is_definition)
                st->added++;
            continue;
        }
        if (nw->is_definition && old->is_definition) {
            if (!types_same_layout(old->ty, nw->ty)) {
                reload_fail(vm, "global '%s' changes its type", nw->name, NULL);
                return false;
            }
            if (nw->is_constexpr &&
                (!old->init_data || !nw->init_data ||
                 memcmp(old->init_data, nw->init_data, (size_t)nw->ty->size))) {
                reload_fail(vm, "constexpr '%s' changes its value", nw->name,
                            NULL);
                return false;
            }
        }
        // The definition takes over the declaration's storage, which the
        // unchanged functions already address.
        if (nw->is_definition && !old->is_definition) {
            Obj *root = reuse_root(old);
            if (!root->storage_unsized && !types_same_layout(root->ty, nw->ty)) {
                reload_fail(vm, "global '%s' changes its type", nw->name, NULL);
                return false;
            }
            promote_to_definition(vm, promoted, root, nw);
        }
        obj_fn_mut(vm, nw)->reuse_of = old;
    }
    return true;
}

// A rebuilt comptime program does not reach the functions of other files.
static void note_stale_callers(VirtualMachine *vm, Obj *old_head,
                               const char *key) {
    for (Obj *o = old_head; o; o = o->next)
        if (is_file_scope_obj(o) && o->is_function && obj_fn(o)->body && obj_fn(o)->def_begin &&
            !obj_in_file(o, key) &&
            cc_find_comptime_call(vm, obj_fn(o)->def_begin, obj_fn(o)->def_end)) {
            printf("note: comptime code changed; reload the other files that "
                   "call it\n");
            return;
        }
}

// Old definitions from `key` that the new file no longer defines.
static void note_removed(VirtualMachine *vm, Obj *old_head, const char *key,
                         const char *path, ReloadStats *st) {
    for (Obj *o = old_head; o; o = o->next) {
        if (!is_file_scope_obj(o) || !is_defined(o) || !obj_in_file(o, key))
            continue;
        bool still = false;
        for (Obj *nw = vm->compiler.globals; nw != old_head && !still;
             nw      = nw->next)
            still =
                is_file_scope_obj(nw) && is_defined(nw) && same_identity(nw, o);
        // Only the newest Obj of a name is reported.
        for (Obj *p = old_head; p != o && !still; p = p->next)
            if (is_file_scope_obj(p) && is_defined(p) && same_identity(p, o))
                still = true;
        if (!still) {
            printf("note: %s removed from %s; the old definition is kept\n",
                   o->name, path);
            st->removed++;
        }
    }
}

// Drops the Objs that only repeat a live one: their references are resolved,
// and later lookups by name should find the live Obj.
static void unlink_reused(VirtualMachine *vm, Obj *old_head) {
    Obj **link = &vm->compiler.globals;
    while (*link != old_head) {
        if (obj_fn((*link))->reuse_of)
            *link = (*link)->next;
        else
            link = &(*link)->next;
    }
}

// The kept file scope of `input`, in which passes look names up, or NULL.
static Scope **input_scope_slot(VirtualMachine *vm, int input) {
    CcTooling *tl = cc_tooling(vm);
    return input >= 0 && input < tl->input_scope_count &&
                   tl->input_scopes[input]
               ? &tl->input_scopes[input]
               : NULL;
}

// Makes the file's new definitions reachable by name: from the live scope, which
// is the last input's, and from the scope of the file's own input. A static
// stays in its own input's.
static void publish_new(VirtualMachine *vm, Obj *old_head, int input) {
    Scope **slot = input_scope_slot(vm, input);
    Scope  *live = vm->compiler.scope;
    Scope  *own  = slot && *slot != live ? *slot : NULL;
    for (Obj *nw = vm->compiler.globals; nw != old_head; nw = nw->next) {
        if (!is_file_scope_obj(nw) || obj_fn(nw)->reuse_of || obj_fn(nw)->reload_of ||
            !is_defined(nw))
            continue;
        if (!own || !nw->is_static)
            push_scope(vm, nw->name, (int)strlen(nw->name))->var = nw;
        if (own) {
            vm->compiler.scope = own;
            push_scope(vm, nw->name, (int)strlen(nw->name))->var = nw;
            vm->compiler.scope = live;
        }
    }
}

// Gives `kept` the reloaded file's names, which a later pass may use: new ones,
// and the new meaning of a typedef, enumerator or tag. A declared object keeps
// its entry, which reaches the linked one.
static void keep_names(VirtualMachine *vm, Scope *fresh, Scope *kept) {
    Scope *live        = vm->compiler.scope;
    vm->compiler.scope = kept;
    for (VarScopeNode *v = fresh->vars; v; v = v->next) {
        VarScope *nw = scope_find_var(kept, v->name, v->name_len);
        if (nw && (v->var || nw->var))
            continue;
        if (!nw)
            nw = push_scope(vm, v->name, v->name_len);
        memcpy(nw, v, offsetof(VarScopeNode, name));
        if (nw->var)
            nw->var = reuse_root(nw->var);
    }
    for (TagScopeNode *t = fresh->tags; t; t = t->next) {
        TagScopeNode *old =
            hashmap_get2(&kept->tag_map, t->name, t->name_len);
        if (old) {
            old->ty = t->ty;
            continue;
        }
        TagScopeNode *nw =
            arena_alloc(&vm->compiler.parser_arena, sizeof *nw);
        *nw        = *t;
        nw->next   = kept->tags;
        kept->tags = nw;
        hashmap_put2_borrowed(&kept->tag_map, nw->name, nw->name_len, nw);
    }
    vm->compiler.scope = live;
}

static bool has_old_definition_in(Obj *old_head, const char *key) {
    for (Obj *o = old_head; o; o = o->next)
        if (is_file_scope_obj(o) && o->is_function && obj_fn(o)->body &&
            obj_in_file(o, key))
            return true;
    return false;
}

static int last_input_iter(char *key, int keylen, void *val, void *data) {
    (void)key;
    (void)keylen;
    int *last = data;
    if ((int)(intptr_t)val - 1 > *last)
        *last = (int)(intptr_t)val - 1;
    return 0;
}

static int last_input(VirtualMachine *vm) {
    int last = CC_SESSION_INPUT;
    hashmap_foreach(&vm->compiler.deps.tu_inputs, last_input_iter, &last);
    return last;
}

// Puts the macros of a new reading of `path` in the session's table: a file of
// the command line replaces it, a loaded file only what it defines.
static void apply_reread(VirtualMachine *vm, HashMap *reread, bool whole,
                         const char *path) {
    if (whole)
        hashmap_restore(&vm->compiler.macros, hashmap_snapshot(reread));
    else
        cc_preprocessor_merge_file(vm, reread, path);
}

// quiet_noop: a file with nothing to redefine prints nothing (--watch reloads
// every file of the program on each change).
static int reload_locked(VirtualMachine *vm, const char *path,
                         bool quiet_noop) {
    if (vm->dbg.host_fault_signal) {
        fprintf(stderr, "error: cannot reload after a host fault; execution "
                        "cannot resume\n");
        return -1;
    }
    if (vm->compiler.compile_only) {
        fprintf(stderr, "error: reload is VM-only\n");
        return -1;
    }
    char resolved[PATH_MAX];
    if (!realpath(path, resolved)) {
        fprintf(stderr, "error: reload: cannot open '%s'\n", path);
        return -1;
    }

    Obj *old_head = vm->compiler.globals;
    if (!has_old_definition_in(old_head, resolved) &&
        !hashmap_get(&vm->compiler.deps.tu_deps, resolved)) {
        fprintf(stderr, "error: reload: '%s' is not a file of this program\n",
                path);
        return -1;
    }

    // No queue is held back for a rollback here.
    cc_comptime_macros_sweep(vm);

    jmp_buf             jb;
    jmp_buf            *saved_jb     = vm->error_jmp_buf;
    Obj                *saved_fn     = vm->compiler.current_fn;
    Obj                *saved_locals = vm->compiler.locals;
    CcPreprocessorState pp           = cc_preprocessor_begin_reload(vm);
    volatile bool       pp_active    = true;
    HashMap            *saved_deps   = vm->compiler.deps.dep_set;
    volatile bool       deps_changed = false;
    Scope *volatile fresh            = NULL;
    MacroFn      *old_fns            = vm->compiler.comptime.macro_fns;
    int           old_pending        = vm->compiler.comptime_pending_includes.len;
    // A reload replaces queued comptime code in place.
    ComptimeText *old_queue =
        malloc((size_t)(old_pending + 1) * sizeof *old_queue);
    if (!old_queue)
        error("out of memory for a reload");
    if (old_pending)
        memcpy(old_queue, vm->compiler.comptime_pending_includes.data,
               (size_t)old_pending * sizeof *old_queue);
    CcComptimeReload ctr             = {0};
    ComptimeVar  *old_vars           = vm->compiler.comptime.comptime_vars;
    Obj             *old_macro_globals  = vm->compiler.comptime.macro_globals;
    CompileError *err_tail           = vm->errors_tail;
    int           err_count          = vm->error_count;
    int           old_input          = vm->compiler.comptime.cur_input;
    int           old_forwards       = vm->compiler.runtime_forwards;
    CcCodeMark    mark               = {0};
    size_t        old_tls            = vm->tls_template_size;
    int           old_slots          = vm->unsized_slots;
    ReloadStats   st                 = {0};
    Promoted      promoted           = {0};
    int           rc                 = -1;
    vm->error_jmp_buf                = &jb;
    bool             root;
    int              input = cc_reload_input(vm, resolved, &root);
    CcSyntaxReplaced old_syntax;
    cc_syntax_replace_begin(vm, input, root ? NULL : resolved, &old_syntax);
    CcSyntaxMark syntax     = cc_syntax_mark(vm);
    int          old_passes = cc_tooling(vm)->num_passes[CC_PASS_FUNCTION];
    int old_var_passes = cc_tooling(vm)->num_passes[CC_PASS_VARIABLE];
    // What the file's #defines become once the reload is kept.
    HashMap *volatile reread          = NULL;
    volatile bool     replaces_macros = false;
    HashMap *volatile before          = NULL; // the table to put back
    // While the reload expands, passes see the new text ahead of the old.
    Scope **volatile swapped = NULL;
    Scope *volatile  kept    = NULL;
    CcScopeMarks     scopes  = cc_input_scopes_mark(vm);

    cc_session_comptime_begin(vm);
    if (setjmp(jb) == 0) {
        vm->compiler.comptime.macro_fns_floor     = old_fns;
        vm->compiler.comptime.comptime_vars_floor = old_vars;
        vm->compiler.comptime.cur_input           = input;
        if (!root)
            cc_preprocessor_seed(vm, resolved);
        Token *tok                       = cc_preprocess(vm, resolved);
        vm->compiler.comptime.macro_fns_floor     = NULL;
        vm->compiler.comptime.comptime_vars_floor = NULL;
        deps_changed = true;
        if (!tok)
            error("failed to preprocess %s", path);
        if (root)
            cc_syntax_end_input(vm, input, tok);
        // Comptime code sees the macros of the last input, so a new reading of
        // it replaces them.
        replaces_macros = root && input == last_input(vm);
        if (input == CC_SESSION_INPUT || replaces_macros) {
            reread  = malloc(sizeof(HashMap));
            *reread = hashmap_snapshot(&vm->compiler.macros);
        }
        cc_preprocessor_restore(vm, pp);
        pp_active = false;

        // The comptime rebuild reads the macros the reload will leave.
        if (reread) {
            HashMap *keep = malloc(sizeof *keep);
            *keep         = hashmap_snapshot(&vm->compiler.macros);
            before        = keep;
            apply_reread(vm, reread, replaces_macros, resolved);
        }
        if (!cc_comptime_reload(vm, old_fns, old_vars, old_pending, &ctr,
                                resolved, tok))
            goto refused;
        if (before) {
            hashmap_restore(&vm->compiler.macros, *before);
            free(before);
            before = NULL;
        }
        Obj *generated = cc_session_expand_syntax(
            vm, resolved, input, &tok, cc_syntax_since(vm, &syntax));
        Obj *calls = cc_run_file_scope_calls(vm, resolved, &tok);
        if (calls) {
            Obj *tail = calls;
            while (tail->next)
                tail = tail->next;
            tail->next = generated;
            generated  = calls;
        }
        // The parse resolves the generated globals' extern declarations.
        vm->compiler.comptime.macro_globals = generated;
        fresh                      = cc_parse_file_isolated(vm, tok);
        // The parse takes over the statics the calls named.
        generated                  = vm->compiler.comptime.macro_globals;
        vm->compiler.comptime.macro_globals = old_macro_globals;
        if (vm->error_count > err_count)
            goto refused;
        if (generated) {
            Obj *tail = generated;
            while (tail->next)
                tail = tail->next;
            tail->next           = vm->compiler.globals;
            vm->compiler.globals = generated;
        }

        const char *kind = NULL;
        char       *name =
            (char *)changed_declaration(vm->compiler.scope, fresh, &kind);
        if (name) {
            reload_fail(vm, "%s '%s' changes layout; nothing reloaded", kind,
                        name);
            free(name);
            goto refused;
        }
        if (!match_objects(vm, old_head, &st, &promoted,
                           ctr.rebuilt || cc_comptime_is_stale(vm, resolved)))
            goto refused;
        swapped = input_scope_slot(vm, input);
        if (swapped) {
            kept        = *swapped;
            fresh->next = kept;
            *swapped    = fresh;
        }
        cc_pass_input_new(vm, input, old_head);
        cc_session_expand_macros(vm, old_head, NULL);
        // A pass reports an error and returns.
        if (vm->error_count > err_count)
            goto refused;
        if (swapped) {
            *swapped = kept;
            swapped  = NULL;
        }
        cc_session_comptime_end(vm);

        vm->compiler.current_fn = NULL;
        vm->compiler.locals     = NULL;
        cc_repl_compile_new_marked(vm, old_head, &mark);
        vm->compiler.current_fn = saved_fn;
        vm->compiler.locals     = saved_locals;

        note_removed(vm, old_head, resolved, path, &st);
        if (ctr.rebuilt)
            note_stale_callers(vm, old_head, resolved);
        publish_new(vm, old_head, input);
        Scope **own = input_scope_slot(vm, input);
        if (own)
            keep_names(vm, fresh, *own);
        unlink_reused(vm, old_head);
        debugger_reresolve_breakpoints(vm);
        if (!quiet_noop || st.changed || st.added)
            printf("reloaded %s: %d changed, %d unchanged, %d new\n", path,
                   st.changed, st.unchanged, st.added);
        cc_deps_commit(vm);
        cc_comptime_expanded(vm, resolved, ctr.rebuilt);
        cc_comptime_reload_commit(&ctr);
        cc_syntax_replace_commit(&old_syntax);
        if (reread)
            apply_reread(vm, reread, replaces_macros, resolved);
        rc = 0;
        cc_input_scopes_discard(&scopes);
        goto done;
    }

    // An error from the preprocessor, parser or code generator.
    cc_session_comptime_end(vm);
    if (vm->error_message) {
        fputs(vm->error_message, stderr);
        vm->error_message = NULL;
    }
    vm->compiler.comptime.macro_fns_floor     = NULL;
    vm->compiler.comptime.comptime_vars_floor = NULL;
    if (pp_active)
        cc_preprocessor_restore(vm, pp);
    if (mark.started)
        cc_code_discard(vm, &mark);
    if (!deps_changed)
        cc_deps_abort(vm, saved_deps);
refused:
    if (swapped)
        *swapped = kept;
    cc_input_scopes_restore(vm, &scopes);
    cc_tooling(vm)->num_passes[CC_PASS_FUNCTION] = old_passes;
    cc_tooling(vm)->num_passes[CC_PASS_VARIABLE] = old_var_passes;
    cc_syntax_replace_rollback(vm, &old_syntax, &syntax);
    rollback_promoted(&promoted);
    cc_session_comptime_end(vm);
    cc_comptime_reload_rollback(vm, &ctr);
    if (before) {
        hashmap_restore(&vm->compiler.macros, *before);
        free(before);
    }
    free(vm->compiler.comptime_pending_includes.data);
    vm->compiler.comptime_pending_includes =
        (ComptimeQueue){old_queue, old_pending, old_pending + 1};
    old_queue = NULL;
    cc_storage_rollback(vm, old_tls, old_slots);
    if (deps_changed)
        cc_deps_rollback(vm, resolved);
    vm->compiler.globals       = old_head;
    vm->compiler.comptime.macro_fns     = old_fns;
    vm->compiler.comptime.comptime_vars = old_vars;
    vm->compiler.comptime.macro_globals = old_macro_globals;
done:
    if (reread) {
        hashmap_deinit(reread);
        free(reread);
    }
    free(promoted.v);
    free(old_queue);
    vm->compiler.comptime.cur_input        = old_input;
    vm->compiler.runtime_forwards = old_forwards;
    flush_errors(vm, err_tail, err_count);
    vm->error_jmp_buf       = saved_jb;
    vm->compiler.current_fn = saved_fn;
    vm->compiler.locals     = saved_locals;
    if (fresh) {
        hashmap_deinit_borrowed(&fresh->var_map);
        hashmap_deinit_borrowed(&fresh->tag_map);
    }
    return rc;
}

static int reload_file(VirtualMachine *vm, const char *path, bool quiet_noop) {
    bool entered = cccc_main_enter(vm);
    int  rc      = reload_locked(vm, path, quiet_noop);
    cccc_main_leave(vm, entered);
    return rc;
}

void cc_watch_notify(void) {
    cc_request_safe_point();
}

// The files a reload of some changed paths reads again.
typedef struct {
    char **roots;
    int    count, cap;
} ReloadPlan;

static void plan_add(ReloadPlan *p, const char *path) {
    for (int i = 0; i < p->count; i++)
        if (!strcmp(p->roots[i], path))
            return;
    if (p->count == p->cap) {
        p->cap   = p->cap ? p->cap * 2 : 8;
        p->roots = realloc(p->roots, (size_t)p->cap * sizeof *p->roots);
        if (!p->roots)
            error("out of memory for a reload");
    }
    p->roots[p->count++] = strdup(path);
}

// Every root that is `path` or read it. Without one, as for an `#include` typed
// at the REPL, a file that defines functions is read on its own.
static void plan_changed(VirtualMachine *vm, ReloadPlan *p, const char *path) {
    CompilerDeps *deps  = &vm->compiler.deps;
    bool          found = false;
    for (int i = 0; i < deps->tu_roots.len; i++) {
        HashMap *read = hashmap_get(&deps->tu_deps, deps->tu_roots.data[i]);
        if (read && hashmap_get(read, path)) {
            found = true;
            plan_add(p, deps->tu_roots.data[i]);
        }
    }
    if (!found && access(path, R_OK) == 0 &&
        has_old_definition_in(vm->compiler.globals, path))
        plan_add(p, path);
}

// `path` from the current directory when it is below it.
static const char *shown_path(const char *path) {
    char cwd[PATH_MAX], raw[PATH_MAX];
    if (!getcwd(raw, sizeof raw) || !realpath(raw, cwd))
        return path;
    size_t len = strlen(cwd);
    return !strncmp(path, cwd, len) && path[len] == '/' ? path + len + 1 : path;
}

int cc_debug_reload(VirtualMachine *vm, const char *path) {
    char       resolved[PATH_MAX];
    ReloadPlan plan = {0};
    if (realpath(path, resolved))
        plan_changed(vm, &plan, resolved);
    if (!plan.count)
        return reload_file(vm, path, false); // reports why not
    int rc = 0;
    for (int i = 0; i < plan.count; i++) {
        const char *root = plan.roots[i];
        if (reload_file(vm, strcmp(root, resolved) ? shown_path(root) : path,
                        false) != 0)
            rc = -1;
        free(plan.roots[i]);
    }
    free(plan.roots);
    return rc;
}

static int watch_dep_iter(char *key, int keylen, void *val, void *user_data) {
    (void)val;
    (void)user_data;
    char *path = strndup(key, (size_t)keylen);
    cc_watch_add(path);
    free(path);
    return 0;
}

void cc_watch_file(VirtualMachine *vm, const char *path) {
    char     real[PATH_MAX];
    HashMap *read = realpath(path, real)
                        ? hashmap_get(&vm->compiler.deps.tu_deps, real)
                        : NULL;
    if (read)
        hashmap_foreach(read, watch_dep_iter, NULL);
}

// Reloads the files that read a changed path.
void cc_watch_apply(VirtualMachine *vm) {
    // A reload can run guest code (a new global's initializer), which reaches
    // the safe point again; the nested save waits for the outer reload.
    static bool applying;
    if (applying) {
        cc_safe_point_pending = 1;
        return;
    }
    applying = true;

    ReloadPlan plan = {0};
    int        changed;
    char     **paths = cc_watch_take(&changed);
    for (int i = 0; i < changed; i++) {
        plan_changed(vm, &plan, paths[i]);
        free(paths[i]);
    }
    free(paths);

    char **owners = plan.roots;
    int    count  = plan.count;
    for (int i = 0; i < count; i++) {
        const char *shown = shown_path(owners[i]);
        if (reload_file(vm, shown, true) == 0 && cc_watch_active())
            cc_watch_file(vm, owners[i]);
        free(owners[i]);
    }
    free(owners);
    if (cc_watch_active())
        cc_watch_arm();

    applying = false;
    if (cc_safe_point_pending)
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
}
