// A live session: adding source to a VM whose program already runs, and undoing
// it when it does not compile.

#include "bytecode.h"
#include "codegen_internal.h"
#include "frontend.h"
#include "lang.h"
#include "host.h"
#include "vm_runtime.h"

static void save_global(CcExprSnapshot *snap, Obj *o) {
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

CcExprSnapshot cc_expr_snapshot(VirtualMachine *vm) {
    Scope         *sc = vm->compiler.scope;
    CcExprSnapshot snap;
    snap.scope        = sc;
    snap.transient    = cc_parse_transient_save(vm);
    snap.var_map_snap = hashmap_snapshot_borrowed(&sc->var_map);
    snap.tag_map_snap = hashmap_snapshot_borrowed(&sc->tag_map);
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
            save_global(&snap, o);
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

void cc_expr_snapshot_discard(CcExprSnapshot *snap) {
    hashmap_discard_borrowed(&snap->var_map_snap);
    hashmap_discard_borrowed(&snap->tag_map_snap);
    free(snap->bodiless);
    free(snap->uninit);
}

void cc_expr_snapshot_restore(VirtualMachine *vm, CcExprSnapshot *snap) {
    // The failed unit may have stopped inside a function's scope.
    Scope *sc = vm->compiler.scope = snap->scope;
    cc_parse_transient_restore(vm, &snap->transient);
    hashmap_restore_borrowed(&sc->var_map, snap->var_map_snap);
    hashmap_restore_borrowed(&sc->tag_map, snap->tag_map_snap);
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

typedef struct {
    VirtualMachine *vm;
    Token *(*preprocess)(VirtualMachine *, const void *, const void *);
    const void     *a, *b;
    CcExprSnapshot *snap;
    CcCodeMark     *mark;
    void           *unit; // the comptime engine's
    Token          *tok;
} MoreJob;

static void compile_more_job(void *p) {
    MoreJob        *j   = p;
    VirtualMachine *vm  = j->vm;
    const ComptimeVmHooks *ct = vm->comptime_hooks;
    Token *tok = j->preprocess(vm, j->a, j->b);
    cc_stop_after_errors(vm, 0);
    if (ct) {
        tok = ct->unit_tokens(vm, j->unit, tok);
        cc_stop_after_errors(vm, 0);
    }
    j->tok = tok = cc_drop_emit_markers(tok);
    Node        *expr;
    ReplUnitKind kind = cc_parse_repl_unit(vm, tok, &expr);
    if (ct && ct->unit_parsed(vm, j->unit, j->snap) && kind == REPL_UNIT_EMPTY)
        kind = REPL_UNIT_DECL;
    if (kind != REPL_UNIT_EMPTY && kind != REPL_UNIT_DECL)
        error_tok(vm, expr->tok, "expected a declaration, not an expression");
    cc_stop_after_errors(vm, 0);
    if (ct) {
        if (kind == REPL_UNIT_DECL)
            ct->unit_expand(vm, j->snap->globals_head);
        ct->unit_end(vm);
        cc_stop_after_errors(vm, 0);
    }
    cc_link_program(vm, vm->compiler.globals);
    if (kind == REPL_UNIT_DECL)
        cc_repl_compile_new_marked(vm, j->snap->globals_head, j->mark);
}

static void add_new_functions(VirtualMachine *vm, const CcExprSnapshot *snap) {
    int count = snap->num_bodiless;
    for (Obj *o = vm->compiler.globals; o != snap->globals_head; o = o->next)
        count++;
    Obj **fns = malloc(((size_t)count + 1) * sizeof *fns);
    if (!fns)
        error("out of memory for the program's functions");
    // Both lists are newest first.
    int at = count;
    for (Obj *o = vm->compiler.globals; o != snap->globals_head; o = o->next)
        if (o->is_function && obj_fn(o)->code_addr)
            fns[--at] = o;
    for (int i = 0; i < snap->num_bodiless; i++)
        if (obj_fn(snap->bodiless[i])->code_addr)
            fns[--at] = snap->bodiless[i];
    cc_add_program_functions(vm, fns + at, count - at);
    free(fns);
}

bool cc_defined_in_source(VirtualMachine *vm, const Obj *fn) {
    const CcExprSnapshot *start = vm->compiler.source_start;
    if (!start)
        return false;
    for (Obj *o = vm->compiler.globals; o && o != start->globals_head;
         o = o->next)
        if (o == fn)
            return true;
    for (int i = 0; i < start->num_bodiless; i++)
        if (start->bodiless[i] == fn)
            return true;
    return false;
}

void cc_begin_program(VirtualMachine *vm) {
    Token *eof = tokenize_string(vm, "<start>", "");
    convert_pp_tokens(vm, eof);
    parse(vm, eof);
    cc_repl_compile_new(vm, NULL);
}

void cc_compile_more(VirtualMachine *vm,
                     Token *(*preprocess)(VirtualMachine *, const void *,
                                          const void *),
                     const void *a, const void *b) {
    CcExprSnapshot      snap     = cc_expr_snapshot(vm);
    CcPreprocessorState pp       = cc_preprocessor_save(vm);
    CcCodeMark          mark     = {0};
    jmp_buf            *outer    = vm->error_jmp_buf;
    Obj                *fn       = vm->compiler.current_fn;
    Obj                *locals   = vm->compiler.locals;
    bool                redefine = vm->compiler.allow_fn_redefinition;
    jmp_buf             jb;
    CcLinkState         linked   = cc_link_state(vm);

    const ComptimeVmHooks *ct = vm->comptime_hooks;
    MoreJob job = {vm, preprocess, a, b, &snap, &mark, NULL, NULL};
    // Both preprocess callbacks take the source's name first.
    if (ct)
        job.unit = ct->unit_begin(vm, a);

    vm->error_jmp_buf                  = &jb;
    vm->compiler.current_fn            = NULL;
    vm->compiler.locals                = NULL;
    vm->compiler.allow_fn_redefinition = vm->has_program;
    vm->compiler.source_start          = &snap;
    volatile bool failed               = true;
    if (setjmp(jb) == 0) {
        cc_on_large_stack(vm, compile_more_job, &job);
        failed = false;
    }
    vm->error_jmp_buf                  = outer;
    vm->compiler.allow_fn_redefinition = redefine;
    vm->compiler.source_start          = NULL;
    vm->compiler.current_fn            = fn;
    vm->compiler.locals                = locals;
    if (failed) {
        if (ct) {
            ct->unit_abort(vm, job.unit);
            ct->unit_end(vm);
        }
        // Before the globals: it is found by the refused functions' addresses.
        cc_code_discard(vm, &mark);
        if (ct)
            ct->unit_rollback(vm, job.unit);
        cc_expr_snapshot_restore(vm, &snap);
        cc_preprocessor_restore(vm, pp);
        cc_link_restore(vm, linked);
    } else {
        cc_patch_new_cdata_relocs(vm, linked.data_relocs);
        add_new_functions(vm, &snap);
        if (ct)
            ct->unit_commit(vm, job.unit, job.tok);
        cc_expr_snapshot_discard(&snap);
        cc_preprocessor_discard(&pp);
    }
    if (failed)
        longjmp(*outer, 1);
}
