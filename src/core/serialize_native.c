// What a host compiler needs to build a lowered program, and the embedding
// calls that write one.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "serialize_internal.h"

// Defined in src/core/codegen_regalloc.c.
int find_ffi_function(VirtualMachine *vm, const char *name);

static void push_flag(StringArray *out, const char *prefix, const char *value) {
    size_t len  = strlen(prefix) + strlen(value) + 1;
    char  *flag = malloc(len);
    if (!flag)
        error("failed to allocate a compiler flag");
    snprintf(flag, len, "%s%s", prefix, value);
    strarray_push(out, flag);
}

void cc_native_semantic_flags(VirtualMachine *vm, Obj *prog, StringArray *out) {
    // The VM's semantics: signed plain char, no FMA contraction, wrapping
    // signed overflow, no strict aliasing.
    push_flag(out, "-fsigned-char", "");
    push_flag(out, "-ffp-contract=off", "");
    push_flag(out, "-fwrapv", "");
    push_flag(out, "-fno-strict-aliasing", "");
    if (vm->compiler.ms_extensions)
        push_flag(out, "-fms-extensions", "");
    if (vm->compiler.freestanding)
        push_flag(out, "-ffreestanding", "");
    // The front end already warned under cccc's own -W options.
    push_flag(out, "-w", "");
    // A program's own definition of a library function replaces the library
    // one, so the host compiler must not expand calls to it as its builtin.
    for (Obj *obj = prog; obj; obj = obj->next)
        if (obj->is_function && obj_fn(obj)->body && !obj->is_static &&
            (find_ffi_function(vm, obj->name) >= 0 ||
             !strcmp(obj->name, "alloca")))
            push_flag(out, "-fno-builtin-", obj->name);
}

void cc_set_native_output(VirtualMachine *vm) {
    vm->compiler.native_output     = true;
    vm->compiler.native_mode       = true;
    vm->compiler.serializes_output = true;
}

typedef struct {
    const char *path;
    FILE       *f;
} WriteJob;

static int write_native(VirtualMachine *vm, void *arg) {
    WriteJob *job = arg;
    if (!vm->compiler.native_output)
        error_vm(vm, "cc_set_native_output must come before the source");
    if (!vm->has_program)
        error_vm(vm, "there is no program to write");
    job->f = fopen(job->path, "w");
    if (!job->f)
        error_vm(vm, "cannot write %s: %s", job->path, strerror(errno));
    cc_serialize_program(job->f, vm, vm->compiler.globals, false, false);
    if (cc_has_errors(vm))
        return -1;
    if (fflush(job->f) || ferror(job->f))
        error_vm(vm, "cannot write %s: %s", job->path, strerror(errno));
    return 0;
}

int cc_write_native_c(VirtualMachine *vm, const char *path) {
    WriteJob job = {path, NULL};
    int      rc  = cc_guard_errors(vm, write_native, &job);
    if (job.f)
        fclose(job.f);
    if (job.f && rc)
        remove(path);
    return rc;
}

const char *cc_native_flag(VirtualMachine *vm, int index) {
    if (!vm->compiler.native_output || !vm->has_program || index < 0)
        return NULL;
    StringArray *flags = &vm->compiler.native_flags;
    if (!flags->len) {
        cc_native_semantic_flags(vm, vm->compiler.globals, flags);
        // The host compiler uses its own headers: a directory holding cccc's
        // copies is left out.
        StringArray *dirs = &vm->compiler.include_paths;
        for (int i = 0; i < dirs->len; i++)
            if (!cc_include_dir_is_cccc_bundled(vm, dirs->data[i]))
                push_flag(flags, "-I", dirs->data[i]);
        dirs = &vm->compiler.after_include_paths;
        for (int i = 0; i < dirs->len; i++)
            push_flag(flags, "-idirafter", dirs->data[i]);
        for (int i = 0; i < vm->compiler.pragma_link_libs.len; i++)
            push_flag(flags, "-l", vm->compiler.pragma_link_libs.data[i]);
    }
    if (index < flags->len)
        return flags->data[index];
#ifdef __linux__
    // Known once the C is written.
    if (index == flags->len && vm->compiler.wide_atomics)
        return "-latomic";
#endif
    return NULL;
}
