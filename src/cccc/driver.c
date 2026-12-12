/*
 CCCC compile pipeline: one translation unit per input, preprocessed, parsed,
 linked and macro-expanded. main.c drives it for the command line.

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.
*/

#include "internal.h"
#include "driver.h"

static void define_from_option(VirtualMachine *vm, const char *arg) {
    // Split on a copy: the option string is reused for the host compiler.
    const char *eq = strchr(arg, '=');
    if (!eq) {
        cc_define(vm, (char *)arg, "1");
        return;
    }
    size_t name_len = (size_t)(eq - arg);
    char  *name     = malloc(name_len + 1);
    if (!name)
        error("failed to allocate -D name");
    memcpy(name, arg, name_len);
    name[name_len] = '\0';
    cc_define(vm, name, (char *)eq + 1);
    free(name);
}

void cc_unit_apply_options(VirtualMachine *vm, const CcUnit *u) {
    // User include paths take precedence via search order.
    for (int i = 0; i < u->ninclude_dirs; i++)
        cc_include(vm, u->include_dirs[i]);
    for (int i = 0; i < u->ndefines; i++)
        define_from_option(vm, u->defines[i]);
    for (int i = 0; i < u->nundefs; i++)
        cc_undef(vm, (char *)u->undefs[i]);
}

void cc_unit_setup(VirtualMachine *vm, CcUnit *u) {
    if (!u->skip_stdlib)
        cc_load_stdlib(vm);
    cc_unit_apply_options(vm, u);

    // Baseline for each translation unit's macro table (-D/-U only).
    vm->compiler.cli_macro_snapshot     = hashmap_snapshot(&vm->compiler.macros);
    vm->compiler.has_cli_macro_snapshot = true;

    vm->compiler.skip_preprocess       = u->skip_preprocess;
    vm->compiler.forced_includes       = u->preludes;
    vm->compiler.forced_includes_count = u->npreludes;

    // The serializer asks whether an Obj comes from any input, not only the
    // first. Keys are borrowed and outlive the VM.
    for (int i = 0; i < u->ninputs; i++)
        hashmap_put_borrowed(&vm->compiler.command_line_inputs,
                             u->inputs[i], (void *)(intptr_t)1);
}

int cc_unit_report(VirtualMachine *vm) {
    if (!cc_has_errors(vm) && vm->warning_count == 0)
        return 0;
    cc_print_all_errors(vm);
    if (cc_has_errors(vm))
        return 1;
    // Printed once: later checkpoints reprint the whole list.
    cc_clear_errors(vm);
    return 0;
}

// testing.h/building.h, when the mode or the input's own attributes ask for
// them, as one declaration list.
static Token *mode_header_decls(VirtualMachine *vm, const CcUnit *u,
                                const char *input) {
    bool wants_test = false, wants_build = false;
    cc_scan_source_for_mode_attrs(input, &wants_test, &wants_build);
    Token *decls = NULL;
    if (u->testing || wants_test)
        decls = cc_inject_test_header(vm);
    if (u->building || wants_build) {
        Token *build_decls = cc_inject_build_header(vm);
        if (build_decls && decls) {
            Token *tail = build_decls;
            while (tail->next && tail->next->kind != TK_EOF)
                tail = tail->next;
            tail->next = decls;
        }
        if (build_decls)
            decls = build_decls;
    }
    return decls;
}

int cc_unit_preprocess(VirtualMachine *vm, CcUnit *u) {
    u->tokens = calloc((size_t)u->ninputs, sizeof(Token *));
    vm->compiler.emit_directives_tu_starts =
        calloc((size_t)u->ninputs, sizeof(int));
    vm->compiler.emit_directives_tu_starts_count = u->ninputs;
    for (int i = 0; i < u->ninputs; i++) {
        vm->compiler.emit_directives_tu_starts[i] =
            vm->compiler.emit_directives.len;

        // Each input is its own translation unit with its own preprocessor
        // state. The reset also drops the mode headers' macros, so each
        // input gets the headers again.
        if (i > 0)
            cc_reset_preprocessor_state_for_next_tu(vm);
        Token *decls = mode_header_decls(vm, u, u->inputs[i]);

        vm->compiler.cur_input = i;
        u->tokens[i]           = cc_preprocess(vm, u->inputs[i]);
        if (!u->tokens[i]) {
            fprintf(stderr, "error: failed to preprocess %s\n", u->inputs[i]);
            return 1;
        }
        cc_syntax_end_input(vm, i, u->tokens[i]);

        if (decls) {
            Token *last = decls;
            while (last->next && last->next->kind != TK_EOF)
                last = last->next;
            last->next   = u->tokens[i];
            u->tokens[i] = decls;
        }
    }
    return cc_unit_report(vm);
}

int cc_unit_parse(VirtualMachine *vm, CcUnit *u) {
    // Inline (#pragma macro inline) macros run before parsing and prepend
    // declarations of what they generate to every input.
    cc_execute_inline_macros(vm, u->tokens, u->ninputs);

    // After the comptime pass, so comptime code calling Assert is an
    // unresolved symbol rather than a jump through an unset jmp_buf.
    if (u->testing || vm->compiler.test_fns)
        cc_load_test_runtime(vm);
    if (u->building || vm->compiler.build_fns || vm->compiler.build_target_fns)
        cc_load_build_runtime(vm);
    cc_load_symbolize_runtime(vm);

    u->progs = calloc((size_t)u->ninputs, sizeof(Obj *));
    for (int i = 0; i < u->ninputs; i++) {
        // Leave the previous input's file scope; the last one stays open for
        // comptime expansion (see cc_leave_top_file_scope).
        if (i > 0)
            cc_leave_top_file_scope(vm);
        vm->compiler.parse_seed = cc_preparse_seed(vm, i);
        vm->compiler.cur_input  = i;
        // NULL is an input with no definitions, not an error; errors are
        // checked below.
        u->progs[i] = cc_parse(vm, u->tokens[i]);
        if (!u->progs[i] && vm->compiler.macro_globals && u->ninputs == 1)
            u->progs[i] = vm->compiler.macro_globals;
    }
    if (cc_has_errors(vm)) {
        cc_print_all_errors(vm);
        return 1;
    }
    return 0;
}

static bool declares_object(const Obj *prog) {
    for (const Obj *o = prog; o; o = o->next)
        if (!o->is_function && !o->is_definition && !o->is_tentative &&
            !o->init_data)
            return true;
    return false;
}

int cc_unit_link(VirtualMachine *vm, CcUnit *u, bool allow_empty) {
    // With several inputs, or when they declare an object an input defines,
    // the generated definitions are linked as a program of their own, so the
    // linker rejects a second definition as it does between inputs.
    Obj  *generated        = vm->compiler.macro_globals;
    bool  generated_linked = generated &&
                            (u->ninputs > 1 || (generated != u->progs[0] &&
                                                declares_object(generated)));
    Obj **link_in          = u->progs;
    if (generated_linked) {
        link_in    = malloc(sizeof(Obj *) * (size_t)(u->ninputs + 1));
        link_in[0] = generated;
        memcpy(link_in + 1, u->progs, sizeof(Obj *) * (size_t)u->ninputs);
    }
    Obj *prog = cc_link_progs(vm, link_in, u->ninputs + generated_linked);
    if (generated_linked)
        free(link_in);
    // An all-comptime input links to nothing: valid lowered output (-m,
    // -c=generated), nothing to compile or run otherwise.
    if (!prog && !allow_empty) {
        fprintf(stderr, "error: input defines no functions or variables\n");
        return 1;
    }

    // Definitions generated before parsing join the program.
    if (!generated_linked && generated && prog != generated) {
        Obj *tail = generated;
        while (tail->next)
            tail = tail->next;
        tail->next = prog;
        prog       = generated;
    }

    vm->compiler.globals       = prog;
    vm->compiler.macro_globals = NULL;
    u->prog                    = prog;

    cc_expand_macros(vm, prog);
    return cc_unit_report(vm);
}
