// a native build: lower a compiled program to C and build it with the host
// compiler. Used by the command line and by RunNative.

#include "internal.h"
#include "driver.h"
#include <unistd.h>

// Defined in src/core/codegen_regalloc.c.
int find_ffi_function(VirtualMachine *vm, const char *name);

// The serializer emits GNU C11 whatever --std= names.
#define NATIVE_STD_PROBE_FLAGS                                                 \
    (CCCC_STD_PROBE_PREFER_GNU | CCCC_STD_PROBE_C11_FLOOR)

// Unlike POSIX dirname(), leaves its argument alone; <libgen.h> is a
// guest-only header here.
static char *host_dirname_dup(const char *path) {
    if (!path || !*path)
        return strdup(".");
    const char *slash = strrchr(path, '/');
    if (!slash)
        return strdup(".");
    if (slash == path)
        return strdup("/");
    size_t len = (size_t)(slash - path);
    char  *dir = malloc(len + 1);
    memcpy(dir, path, len);
    dir[len] = '\0';
    return dir;
}

// One -I per distinct input directory, so the quoted #includes replayed into
// the lowered file (which sits in a temporary directory) still resolve.
typedef struct {
    ArgVec *cc_args;
    char  **seen;
    int     seen_len;
    int     seen_cap;
} NativeIncludeDirCtx;

static int push_input_dir_i(char *key, int keylen, void *val, void *user_data) {
    (void)keylen;
    (void)val;
    NativeIncludeDirCtx *ctx = user_data;
    char                *dir = host_dirname_dup(key);
    for (int i = 0; i < ctx->seen_len; i++) {
        if (strcmp(ctx->seen[i], dir) == 0) {
            free(dir);
            return 0;
        }
    }
    if (ctx->seen_len == ctx->seen_cap) {
        ctx->seen_cap = ctx->seen_cap ? ctx->seen_cap * 2 : 8;
        ctx->seen     = realloc(ctx->seen, sizeof(char *) * ctx->seen_cap);
    }
    ctx->seen[ctx->seen_len++] = dir;
    argv_push(ctx->cc_args, "-I");
    argv_push(ctx->cc_args, dir);
    return 0;
}

// argv_push() keeps the pointer, so an assembled flag lives on the heap until
// the spawn.
static void push_owned_flag(ArgVec *cc_args, StringArray *owned,
                            const char *prefix, const char *value) {
    size_t len  = strlen(prefix) + strlen(value) + 1;
    char  *flag = malloc(len);
    if (!flag)
        error("failed to allocate native cc flag");
    snprintf(flag, len, "%s%s", prefix, value);
    strarray_push(owned, flag);
    argv_push(cc_args, flag);
}

// Writes the lowered program to a temporary file; 0 on success.
static int write_lowered(VirtualMachine *vm, Obj *prog, const char *path,
                         const CcNativeBuild *b) {
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "error: failed to open %s: %s\n", path,
                strerror(errno));
        return 1;
    }
    cc_serialize_program(f, vm, prog, false, b->test_harness,
                         b->no_emit_tests);
    // The serializer reports through the error list, warnings included.
    bool failed = cc_has_errors(vm);
    if (failed || vm->warning_count > 0) {
        cc_print_all_errors(vm);
        cc_clear_errors(vm);
    }
    if (fclose(f) != 0 && !failed) {
        fprintf(stderr, "error: failed to write %s: %s\n", path,
                strerror(errno));
        failed = true;
    }
    return failed;
}

int cc_native_build(VirtualMachine *vm, Obj *prog, const CcNativeBuild *b) {
    if (!b->out) {
        fprintf(stderr,
                "error: a native build requires -o <file> (no output path given)\n");
        return 1;
    }

    char *cc = cccc_find_native_cc();
    if (!cc)
        return 1;

    // Check the dialect before lowering, so a --std= the host cannot honour
    // is a cccc error rather than a host-compiler failure.
    if (b->std &&
        !cccc_resolve_host_std(
            vm, cc, NATIVE_STD_PROBE_FLAGS | CCCC_STD_PROBE_EXPLICIT)) {
        char spellings[96];
        cccc_host_std_spellings(
            vm, NATIVE_STD_PROBE_FLAGS | CCCC_STD_PROBE_EXPLICIT, spellings,
            sizeof(spellings));
        fprintf(stderr,
                "error: a native build: --std=%s: the emitted C requires a C11 "
                "host dialect and compiler '%s' accepts none of the -std= "
                "spellings tried (%s)\n",
                b->std, cc, spellings);
        free(cc);
        return 1;
    }
    if (!b->std && !cccc_resolve_host_std(vm, cc, NATIVE_STD_PROBE_FLAGS) &&
        !cccc_host_default_has_c11(cc)) {
        fprintf(stderr,
                "error: a native build: host compiler '%s' accepts no -std= "
                "spelling of C11 or later, and its own default dialect does "
                "not implement _Atomic/_Thread_local/_Static_assert/"
                "_Alignas/_Complex, which the emitted C requires\n",
                cc);
        free(cc);
        return 1;
    }

    char *source_path = make_tmp_path(".c");
    if (!source_path) {
        fprintf(stderr, "error: failed to create native source file\n");
        free(cc);
        return 1;
    }
    if (write_lowered(vm, prog, source_path, b)) {
        unlink(source_path);
        free(source_path);
        free(cc);
        return 1;
    }

    ArgVec      cc_args = {0};
    StringArray owned   = {0};
    argv_push(&cc_args, cc);
    argv_push(&cc_args, source_path);
    if (b->asm_only)
        argv_push(&cc_args, "-S");
    else if (b->object_only)
        argv_push(&cc_args, "-c");
    if (b->debug_info)
        argv_push(&cc_args, "-g");
    if (b->strip && !b->object_only)
        argv_push(&cc_args, "-s");
    argv_push(&cc_args, "-o");
    argv_push(&cc_args, b->out);
    // Spellings differ between compilers (gcc wants -std=c2x for c23).
    const char *resolved_std = cccc_resolve_host_std(
        vm, cc,
        NATIVE_STD_PROBE_FLAGS | (b->std ? CCCC_STD_PROBE_EXPLICIT : 0));
    if (resolved_std)
        push_owned_flag(&cc_args, &owned, "-std=", resolved_std);
    NativeIncludeDirCtx incdir_ctx = {&cc_args, NULL, 0, 0};
    hashmap_foreach(&vm->compiler.command_line_inputs, push_input_dir_i,
                    &incdir_ctx);
    // A directory holding cccc's own headers goes last, so it cannot shadow
    // the host headers an #include_next hand-off reaches.
    for (int i = 0; i < b->ninclude_dirs; i++) {
        bool bundled = cc_include_dir_is_cccc_bundled(vm, b->include_dirs[i]);
        argv_push(&cc_args, bundled ? "-idirafter" : "-I");
        argv_push(&cc_args, b->include_dirs[i]);
    }
    // Fetched URLs are mirrored under URL-shaped paths, so a URL #include
    // replayed from an ordinary header resolves as written.
    if (vm->compiler.url_mirror_used && vm->compiler.url_cache_dir) {
        argv_push(&cc_args, "-idirafter");
        argv_push(&cc_args, vm->compiler.url_cache_dir);
    }
    for (int i = 0; i < b->ndefines; i++)
        push_owned_flag(&cc_args, &owned, "-D", b->defines[i]);
    for (int i = 0; i < b->nundefs; i++)
        push_owned_flag(&cc_args, &owned, "-U", b->undefs[i]);
    if (!b->object_only) {
        for (int i = 0; i < b->nlib_dirs; i++) {
            argv_push(&cc_args, "-L");
            argv_push(&cc_args, b->lib_dirs[i]);
        }
        for (int i = 0; i < b->nlibs; i++)
            push_owned_flag(&cc_args, &owned, "-l", b->libs[i]);
        for (int i = 0; i < b->nlink_args; i++)
            argv_push(&cc_args, b->link_args[i]);
        // Older glibc keeps the C23 math functions in libm and pthreads (the
        // <threads.h> shims call them) in libpthread; last, so they satisfy
        // archives named before them.
        argv_push(&cc_args, "-lm");
        argv_push(&cc_args, "-pthread");
    }
    // The VM's semantics: signed plain char, no FMA contraction, wrapping
    // signed overflow, no strict aliasing.
    argv_push(&cc_args, "-fsigned-char");
    argv_push(&cc_args, "-ffp-contract=off");
    argv_push(&cc_args, "-fwrapv");
    argv_push(&cc_args, "-fno-strict-aliasing");
    if (vm->compiler.ms_extensions)
        argv_push(&cc_args, "-fms-extensions");
    // The front end already warned under cccc's own -W options.
    argv_push(&cc_args, "-w");
    // A program's own definition of a library function replaces the library
    // one, so the host compiler must not expand calls to it as its builtin.
    for (Obj *obj = prog; obj; obj = obj->next)
        if (obj->is_function && obj_fn(obj)->body && !obj->is_static &&
            (find_ffi_function(vm, obj->name) >= 0 ||
             !strcmp(obj->name, "alloca")))
            push_owned_flag(&cc_args, &owned, "-fno-builtin-", obj->name);
    if (b->opt_level != 0) {
        char buf[2] = {(char)('0' + b->opt_level), '\0'};
        push_owned_flag(&cc_args, &owned, "-O", buf);
    }

    int rc = run_argv((char *const *)cc_args.data);

    unlink(source_path);
    free(cc_args.data);
    free(source_path);
    free(cc);
    for (int i = 0; i < incdir_ctx.seen_len; i++)
        free(incdir_ctx.seen[i]);
    free(incdir_ctx.seen);
    for (int i = 0; i < owned.len; i++)
        free(owned.data[i]);
    free(owned.data);
    return rc;
}
