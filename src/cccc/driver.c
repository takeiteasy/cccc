/*
 CCCC compile pipeline: one translation unit per input, preprocessed, parsed,
 linked and macro-expanded. main.c drives it for the command line.

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.
*/

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "host.h"
#include "safety.h"
#include "tooling.h"
#include "tooling.h"
#include "driver.h"
#include "config.h"
#include "comptime_policy.h"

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

        vm->compiler.comptime.cur_input = i;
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
    if (u->testing || vm->compiler.test.test_fns)
        cc_load_test_runtime(vm);
    if (u->building || vm->compiler.test.build_target_fns)
        cc_load_build_runtime(vm);
    cc_load_symbolize_runtime(vm);

    u->progs = calloc((size_t)u->ninputs, sizeof(Obj *));
    for (int i = 0; i < u->ninputs; i++) {
        // Leave the previous input's file scope; the last one stays open for
        // comptime expansion (see cc_leave_top_file_scope).
        if (i > 0)
            cc_leave_top_file_scope(vm);
        vm->compiler.comptime.parse_seed = cc_preparse_seed(vm, i);
        vm->compiler.comptime.cur_input  = i;
        // NULL is an input with no definitions, not an error; errors are
        // checked below.
        u->progs[i] = cc_parse(vm, u->tokens[i]);
        if (!u->progs[i] && vm->compiler.comptime.macro_globals && u->ninputs == 1)
            u->progs[i] = vm->compiler.comptime.macro_globals;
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
    Obj  *generated        = vm->compiler.comptime.macro_globals;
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
    // --lowered), nothing to compile or run otherwise.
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
    vm->compiler.comptime.macro_globals = NULL;
    u->prog                    = prog;

    cc_expand_macros(vm, prog);
    return cc_unit_report(vm);
}

// ---- Comptime driver API (include/cccc/driver.h) ----

#define __CCCC_TAG(n) n
#include "../include/cccc/driver.h"
#include <signal.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    char **v;
    int    n;
} StrList;

static void strlist_add(StrList *l, const char *s) {
    l->v         = realloc(l->v, sizeof(char *) * (size_t)(l->n + 1));
    l->v[l->n++] = s ? strdup(s) : NULL;
}

static void strlist_free(StrList *l) {
    for (int i = 0; i < l->n; i++)
        free(l->v[i]);
    free(l->v);
    *l = (StrList){0};
}

static StrList plugin_opts; // "key=value", from --plugin-opt

void cccc_plugin_opt_add(const char *kv) {
    strlist_add(&plugin_opts, kv);
}

const char *cccc_plugin_opt_get(const char *key) {
    size_t n = key ? strlen(key) : 0;
    // The last --plugin-opt for a key wins.
    for (int i = plugin_opts.n - 1; n && i >= 0; i--)
        if (!strncmp(plugin_opts.v[i], key, n) && plugin_opts.v[i][n] == '=')
            return plugin_opts.v[i] + n + 1;
    return NULL;
}

struct Unit {
    StrList sources; // a path, or a name whose text is in `texts`
    StrList texts;   // parallel to `sources`: NULL for a file
    StrList passes;
    StrList include_dirs;
    StrList defines; // "NAME=value"
    StrList options; // UnitOption words
    bool    native;
};

struct Program {
    VirtualMachine vm;
    StrList        sources;      // the input files, temporaries included
    StrList        inputs;       // sources then passes; borrowed by the VM
    StrList        temps;        // written from source text, removed on free
    StrList        include_dirs; // for RunNative
    StrList        defines;
    Obj           *prog;
    bool           native; // built for RunNative only
    bool           ran;
};

CC_BUILTIN(__builtin_unit_new, 0);
Unit *__builtin_unit_new(void) {
    Unit *u = calloc(1, sizeof *u);
    cccc_comptime_handle_add(__builtin_current_vm, u, CC_H_UNIT);
    return u;
}

CC_BUILTIN(__builtin_unit_add_source, 2);
void __builtin_unit_add_source(Unit *u, const char *path) {
    if (!u || !path)
        return;
    strlist_add(&u->sources, path);
    strlist_add(&u->texts, NULL);
}

CC_BUILTIN(__builtin_unit_add_source_text, 3);
void __builtin_unit_add_source_text(Unit *u, const char *name,
                                    const char *text) {
    if (!u || !name || !text)
        return;
    strlist_add(&u->sources, name);
    strlist_add(&u->texts, text);
}

// A temporary file holding `text`, named after `name`'s extension.
static char *write_temp_source(const char *name, const char *text) {
    const char *dot  = strrchr(name, '.');
    char       *path = make_tmp_path(dot ? dot : ".c");
    FILE       *f    = path ? fopen(path, "w") : NULL;
    // Diagnostics name the source as the caller did.
    bool ok = f && fprintf(f, "#line 1 \"%s\"\n", name) > 0 &&
              fputs(text, f) != EOF;
    if (f && fclose(f) != 0)
        ok = false;
    if (!ok)
        error("UnitAddSourceText: cannot write a temporary file for %s",
              name);
    return path;
}

CC_BUILTIN(__builtin_unit_add_pass_source, 2);
void __builtin_unit_add_pass_source(Unit *u, const char *path) {
    if (u && path)
        strlist_add(&u->passes, path);
}

CC_BUILTIN(__builtin_unit_include, 2);
void __builtin_unit_include(Unit *u, const char *dir) {
    if (u && dir)
        strlist_add(&u->include_dirs, dir);
}

CC_BUILTIN(__builtin_unit_define, 3);
void __builtin_unit_define(Unit *u, const char *name,
                           const char *value) {
    if (!u || !name)
        return;
    size_t len = strlen(name) + (value ? strlen(value) : 1) + 2;
    char  *def = malloc(len);
    snprintf(def, len, "%s=%s", name, value ? value : "1");
    strlist_add(&u->defines, def);
    free(def);
}

bool cccc_vm_flag_option(int opt, const char *arg, uint32_t *flags,
                         uint32_t *named, char *bad, size_t bad_size) {
    switch (opt) {
        case '0':
        case '1':
        case '2':
        case '3':
            // A level replaces the detectors chosen so far.
            *flags = (*flags & ~(uint32_t)CCCC_SAFETY_DETECTORS) |
                     cc_safety_level_bits(opt - '0');
            *named |= CCCC_SAFETY_DETECTORS;
            return true;
        case 1012: // --safety=LIST
            return cc_safety_apply_list(arg, flags, named, bad, bad_size);
        case 'T':
            *flags |= CCCC_THREAD_SAFETY;
            return true;
        case 1116: // -ftrap-fp-divzero
            *flags |= CCCC_TRAP_FP_DIVZERO;
            return true;
    }
    snprintf(bad, bad_size, "%s", "option");
    return false;
}

// Applies one UnitOption word ("-2", "--safety=bounds") to `flags`; an error
// stops compilation.
static void apply_unit_option(const char *word, uint32_t *flags,
                              uint32_t *named) {
    int         opt = 0;
    const char *arg = NULL, *key = NULL;
    char        letter[2] = {0, 0};
    if (word[0] == '-' && word[1] && word[1] != '-' && word[1] != 'f' &&
        !word[2]) {
        opt       = (unsigned char)word[1];
        letter[0] = word[1];
        key       = letter;
    } else if (!strncmp(word, "-f", 2) && cccc_f_flag_code(word + 2)) {
        opt = cccc_f_flag_code(word + 2);
        key = word + 2;
    } else if (!strncmp(word, "--", 2)) {
        size_t n = strcspn(word + 2, "=");
        for (const struct option *o = cccc_long_options; o->name; o++)
            if (strlen(o->name) == n && !strncmp(o->name, word + 2, n)) {
                opt = o->val;
                key = o->name;
                if (word[2 + n] == '=')
                    arg = word + 3 + n;
                if ((o->has_arg == required_argument) != (arg != NULL))
                    key = NULL;
                break;
            }
    }
    int cls = key ? cccc_config_class(key) : -1;
    if (cls < 0)
        error("error: UnitOption: unknown option '%s'", word);
    if (cls == CFG_CLI_ONLY || cls == CFG_USER_ONLY)
        error("error: UnitOption: '%s' is a command-line option", word);
    if (cls == CFG_TRUST &&
        !(cc_tooling(__builtin_current_vm)->comptime_allow & (1u << CT_PROCESS)))
        error("error: UnitOption: '%s' needs --comptime-allow=process", word);
    char bad[64];
    if (!cccc_vm_flag_option(opt, arg, flags, named, bad, sizeof bad))
        error("error: UnitOption: '%s' is not supported by a unit", word);
}

CC_BUILTIN(__builtin_unit_option, 2);
void __builtin_unit_option(Unit *u, const char *opt) {
    if (!u || !opt)
        return;
    // Checked now so a bad word fails at the call, not at UnitCompile.
    uint32_t flags = 0, named = 0;
    apply_unit_option(opt, &flags, &named);
    strlist_add(&u->options, opt);
}

CC_BUILTIN(__builtin_unit_native, 1);
void __builtin_unit_native(Unit *u) {
    if (u)
        u->native = true;
}

CC_BUILTIN(__builtin_unit_free, 1);
void __builtin_unit_free(Unit *u) {
    if (!u)
        return;
    strlist_free(&u->sources);
    strlist_free(&u->texts);
    strlist_free(&u->passes);
    strlist_free(&u->include_dirs);
    strlist_free(&u->defines);
    strlist_free(&u->options);
    free(u);
}

static void strlist_copy(StrList *to, const StrList *from) {
    for (int i = 0; i < from->n; i++)
        strlist_add(to, from->v[i]);
}

// The compile stages on `vm`; 1 after printing errors.
static int compile_unit(VirtualMachine *vm, CcUnit *cu) {
    jmp_buf jb;
    vm->collect_errors = true;
    vm->error_jmp_buf  = &jb;
    if (setjmp(jb)) {
        cc_print_all_errors(vm);
        vm->error_jmp_buf = NULL;
        return 1;
    }
    cc_unit_setup(vm, cu);
    int failed = cc_unit_preprocess(vm, cu) || cc_unit_parse(vm, cu) ||
                 cc_unit_link(vm, cu, false);
    if (!failed) {
        cc_compile(vm, cu->prog);
        failed = cc_unit_report(vm);
    }
    if (!failed)
        cc_patch_cdata_relocs(vm);
    vm->error_jmp_buf = NULL;
    return failed;
}

CC_BUILTIN(__builtin_unit_compile, 1);
Program *__builtin_unit_compile(Unit *u) {
    VirtualMachine *outer = __builtin_current_vm;
    if (!outer || !u || !u->sources.n)
        return NULL;
    Program *p = calloc(1, sizeof *p);
    for (int i = 0; i < u->sources.n; i++) {
        if (!u->texts.v[i]) {
            strlist_add(&p->sources, u->sources.v[i]);
            continue;
        }
        char *path = write_temp_source(u->sources.v[i], u->texts.v[i]);
        strlist_add(&p->temps, path);
        strlist_add(&p->sources, path);
        free(path);
    }
    strlist_copy(&p->include_dirs, &u->include_dirs);
    strlist_copy(&p->defines, &u->defines);
    strlist_copy(&p->inputs, &p->sources);
    strlist_copy(&p->inputs, &u->passes);
    CcUnit cu = {
        .inputs        = (const char **)p->inputs.v,
        .ninputs       = p->inputs.n,
        .include_dirs  = (const char **)u->include_dirs.v,
        .ninclude_dirs = u->include_dirs.n,
        .defines       = (const char **)u->defines.v,
        .ndefines      = u->defines.n,
    };

    VirtualMachine *running = cc_running_vm;
    uint32_t flags = 0, named = 0;
    for (int i = 0; i < u->options.n; i++)
        apply_unit_option(u->options.v[i], &flags, &named);
    cc_init(&p->vm, flags);
    p->vm.compiler.cli_flags_mask = named;
    p->vm.max_errors              = 20;
    p->native                     = u->native;
    p->vm.compiler.native_mode    = u->native;
    int failed                    = compile_unit(&p->vm, &cu);
    p->prog                       = cu.prog;
    cc_running_vm        = running;
    __builtin_current_vm = outer;
    free(cu.tokens);
    free(cu.progs);
    if (failed) {
        __builtin_program_free(p);
        return NULL;
    }
    cccc_comptime_handle_add(outer, p, CC_H_PROGRAM);
    return p;
}

CC_BUILTIN(__builtin_program_free, 1);
void __builtin_program_free(Program *p) {
    if (!p)
        return;
    VirtualMachine *outer = __builtin_current_vm, *running = cc_running_vm;
    cc_destroy(&p->vm);
    cc_running_vm        = running;
    __builtin_current_vm = outer;
    for (int i = 0; i < p->temps.n; i++)
        unlink(p->temps.v[i]);
    strlist_free(&p->temps);
    strlist_free(&p->sources);
    strlist_free(&p->include_dirs);
    strlist_free(&p->defines);
    strlist_free(&p->inputs);
    free(p);
}

// In a forked child: its own process group (a timeout kills the group) and
// the requested output files.
static void child_setup(const RunOptions *o) {
    setpgid(0, 0);
    const char *paths[2] = {o ? o->stdout_path : NULL,
                            o ? o->stderr_path : NULL};
    for (int i = 0; i < 2; i++) {
        if (!paths[i])
            continue;
        int fd = open(paths[i], O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0)
            _exit(127);
        dup2(fd, 1 + i);
        close(fd);
    }
}

// The child's status as a shell reports it; a timeout kills its group.
static int wait_child(pid_t pid, int timeout_ms) {
    int             status;
    struct timespec tick = {0, 5 * 1000 * 1000};
    long            left = timeout_ms;
    for (;;) {
        pid_t r = waitpid(pid, &status, timeout_ms ? WNOHANG : 0);
        if (r == pid)
            break;
        if (r < 0 && errno != EINTR)
            return -1;
        if (r == 0) {
            if (left <= 0) {
                kill(-pid, SIGKILL);
                kill(pid, SIGKILL);
                while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
                    ;
                break;
            }
            nanosleep(&tick, NULL);
            left -= 5;
        }
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
}

// argv for a run: the program name, then the options' arguments.
static char **program_argv(const Program *p, const RunOptions *o,
                       int *argc) {
    int    n    = o && o->argv ? o->argc : 0;
    char **argv = calloc((size_t)n + 2, sizeof(char *));
    argv[0]     = p->inputs.v[0];
    for (int i = 0; i < n; i++)
        argv[i + 1] = (char *)o->argv[i];
    *argc = n + 1;
    return argv;
}

static int run_in_process(Program *p, int argc, char **argv) {
    VirtualMachine *outer = __builtin_current_vm, *running = cc_running_vm;
    VirtualMachine *ffi_vm = cccc_current_ffi_vm();
    p->vm.exit_ends_run    = true;
    fflush(NULL);
    int rc = cc_run(&p->vm, argc, argv);
    fflush(NULL);
    // exit() ends the run by marking the thread as ending.
    cccc_thread_exit_end();
    cccc_ffi_vm_set(ffi_vm);
    cc_running_vm        = running;
    __builtin_current_vm = outer;
    return rc;
}

CC_BUILTIN(__builtin_run_vm, 2);
int __builtin_run_vm(Program *p, const RunOptions *o) {
    if (!p || p->ran || p->native)
        return -1;
    p->ran   = true;
    int    argc;
    char **argv = program_argv(p, o, &argc);
    int    rc;
    if (o && o->isolate) {
        fflush(NULL);
        pid_t pid = fork();
        if (pid == 0) {
            child_setup(o);
            // A crash ends the child with its signal: drop the fault
            // handling the parent's comptime run installed.
            cccc_host_signal_unwind_thread();
            int fatal[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
            for (size_t i = 0; i < sizeof fatal / sizeof *fatal; i++)
                signal(fatal[i], SIG_DFL);
            p->vm.exit_ends_run = true;
            int code            = cc_run(&p->vm, argc, argv);
            fflush(NULL);
            _exit(code & 0xff);
        }
        rc = pid < 0 ? -1 : wait_child(pid, o->timeout_ms);
    } else {
        rc = run_in_process(p, argc, argv);
    }
    free(argv);
    return rc;
}

static int spawn_argv(char **argv, const RunOptions *o) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        child_setup(o);
        execvp(argv[0], argv);
        _exit(127);
    }
    return pid < 0 ? -1 : wait_child(pid, o ? o->timeout_ms : 0);
}

CC_BUILTIN(__builtin_spawn, 3);
int __builtin_spawn(const char **argv, int argc, const RunOptions *o) {
    if (!argv || argc < 1)
        return -1;
    char **v = calloc((size_t)argc + 1, sizeof(char *));
    for (int i = 0; i < argc; i++)
        v[i] = (char *)argv[i];
    int rc = spawn_argv(v, o);
    free(v);
    return rc;
}

static int native_build_here(Program *p, const char *out) {
    VirtualMachine *vm    = &p->vm;
    VirtualMachine *outer = __builtin_current_vm, *running = cc_running_vm;
    StringArray    *link  = &vm->compiler.pragma_link_libs;
    CcNativeBuild   b     = {
              .out           = out,
              .include_dirs  = (const char **)p->include_dirs.v,
              .ninclude_dirs = p->include_dirs.n,
              .defines       = (const char **)p->defines.v,
              .ndefines      = p->defines.n,
              .libs          = (const char **)link->data,
              .nlibs         = link->len,
    };
    // Lowering for the host never emits `#pragma cccc link`.
    bool    saved_native = vm->compiler.native_mode;
    jmp_buf jb;
    int     rc               = 1;
    vm->compiler.native_mode = true;
    vm->collect_errors       = true;
    vm->error_jmp_buf        = &jb;
    if (setjmp(jb))
        cc_print_all_errors(vm);
    else
        rc = cc_native_build(vm, p->prog, &b);
    vm->error_jmp_buf        = NULL;
    vm->compiler.native_mode = saved_native;
    cc_running_vm            = running;
    __builtin_current_vm     = outer;
    return rc;
}

// With options, the build runs in a forked child, so its output can go to
// files and a timeout can stop it.
CC_BUILTIN(__builtin_run_native, 3);
int __builtin_run_native(Program *p, const char *out, const RunOptions *o) {
    if (!p || !out)
        return -1;
    if (!o)
        return native_build_here(p, out);
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        child_setup(o);
        int rc = native_build_here(p, out);
        fflush(NULL);
        _exit(rc & 0xff);
    }
    return pid < 0 ? -1 : wait_child(pid, o->timeout_ms);
}
