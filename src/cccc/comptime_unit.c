// The comptime side of adding one unit of source to a live program, for the
// REPL, `fix` and embedding hosts: what it saves, the steps around the parse,
// and the undoing.

#include "tooling.h"

CcComptimeUnit cc_comptime_unit_begin(VirtualMachine *vm, const char *name,
                                      int input) {
    CcTooling     *tl = cc_tooling(vm);
    CcComptimeUnit u  = {
        .name          = name,
        .input         = input,
        .fns           = vm->compiler.comptime.macro_fns,
        .vars          = vm->compiler.comptime.comptime_vars,
        .pending       = vm->compiler.comptime_pending_includes.len,
        .macro_globals = vm->compiler.comptime.macro_globals,
        .forwards      = vm->compiler.runtime_forwards,
        .outer_input   = vm->compiler.comptime.cur_input,
        .syntax        = cc_syntax_mark(vm),
        .regions       = tl->regions,
        .deps          = vm->compiler.deps.dep_set,
    };
    memcpy(u.passes, tl->num_passes, sizeof u.passes);
    vm->compiler.comptime.cur_input = input;
    cc_session_comptime_begin(vm);
    return u;
}

Token *cc_comptime_unit_tokens(VirtualMachine *vm, CcComptimeUnit *u,
                               Token *tok, bool file_scope_calls) {
    // Declarations alone are compiled too, or their errors would surface at
    // whichever unit next built the comptime program.
    if ((vm->compiler.comptime.macro_fns != u->fns ||
         vm->compiler.comptime.comptime_vars != u->vars ||
         (vm->compiler.comptime_pending_includes.len > u->pending &&
          !cc_tooling(vm)->no_comptime)) &&
        !cc_comptime_reload(vm, u->fns, u->vars, u->pending, &u->reload, NULL,
                            tok))
        longjmp(*vm->error_jmp_buf, 1);

    Obj *generated = cc_session_expand_syntax(vm, u->name, u->input, &tok,
                                              cc_syntax_since(vm, &u->syntax));
    tok = cc_drop_emit_markers(tok);
    if (file_scope_calls && cc_tooling(vm)->macro_prog &&
        cc_find_comptime_call(vm, tok, NULL)) {
        Obj *calls = cc_run_file_scope_calls(vm, u->name, &tok);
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
    return tok;
}

bool cc_comptime_unit_parsed(VirtualMachine *vm, CcComptimeUnit *u,
                             const CcExprSnapshot *snap) {
    for (int i = 0; i < snap->num_uninit; i++)
        if (cc_tooling(vm)->num_passes[CC_PASS_VARIABLE] &&
            snap->uninit[i].obj->init_data)
            snap->uninit[i].obj->init_added = true;

    // The parse takes over the statics the calls named.
    Obj *generated = vm->compiler.comptime.macro_globals;
    vm->compiler.comptime.macro_globals = u->macro_globals;
    if (!generated)
        return false;
    Obj *tail = generated;
    while (tail->next)
        tail = tail->next;
    tail->next           = vm->compiler.globals;
    vm->compiler.globals = generated;
    return true;
}

void cc_comptime_unit_commit(VirtualMachine *vm, CcComptimeUnit *u,
                             Token *tok) {
    cc_comptime_reload_commit(&u->reload);
    cc_session_add_input(vm, tok);
    vm->compiler.comptime.cur_input = u->outer_input;
    vm->compiler.runtime_forwards   = u->forwards;
}

void cc_comptime_unit_abort(VirtualMachine *vm, CcComptimeUnit *u) {
    cc_syntax_rollback(vm, &u->syntax);
    cc_deps_abort(vm, u->deps);
    cc_tooling(vm)->regions = u->regions;
    memcpy(cc_tooling(vm)->num_passes, u->passes, sizeof u->passes);
}

void cc_comptime_unit_rollback(VirtualMachine *vm, CcComptimeUnit *u) {
    cc_comptime_reload_rollback(vm, &u->reload);
    vm->compiler.comptime.macro_fns            = u->fns;
    vm->compiler.comptime.comptime_vars        = u->vars;
    vm->compiler.comptime.macro_globals        = u->macro_globals;
    vm->compiler.runtime_forwards              = u->forwards;
    vm->compiler.comptime.cur_input            = u->outer_input;
    vm->compiler.comptime_pending_includes.len = u->pending;
}
