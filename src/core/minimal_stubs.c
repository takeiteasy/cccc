// Stand-ins for what a minimal core library (`make lib MINIMAL=1`) leaves out:
// the safety detectors (safety_heap.c, safety_stack.c) and the debugger engine
// (debug.c). A VM here never has those flag bits set (CCCC_BUILT_FLAGS), so
// none of these runs.
#include "common.h"
#include "debug.h"
#include "safety.h"
#include "vm_runtime.h"

const VmDebugHooks *cc_debug_hooks_default;

void cc_debug_init(VirtualMachine *vm) { (void)vm; }

void cc_debug_stop(VirtualMachine *vm, const DbgStop *why) {
    (void)vm;
    (void)why;
}

int cc_debug_run(VirtualMachine *vm) { return vm_eval(vm); }

bool cc_debug_step_done(VirtualMachine *vm) {
    (void)vm;
    return false;
}

int cc_debug_check_breakpoint(VirtualMachine *vm) {
    (void)vm;
    return -1;
}

bool cc_debug_check_watchpoints(VirtualMachine *vm, Pc ran) {
    (void)vm, (void)ran;
    return false;
}

void cc_debug_watch_access(VirtualMachine *vm, const void *addr, size_t size,
                           int access) {
    (void)vm, (void)addr, (void)size, (void)access;
}

void cc_debug_refresh_watchpoints(VirtualMachine *vm) { (void)vm; }

void cc_debug_clear_watchpoints(VirtualMachine *vm) { (void)vm; }

void cc_debug_frames_ended(VirtualMachine *vm, long long *slot, bool resumes) {
    (void)vm, (void)slot, (void)resumes;
}

void cc_debug_forget_memory(VirtualMachine *vm, const void *base, size_t size) {
    (void)vm, (void)base, (void)size;
}

int cc_safety_exec(VirtualMachine *vm, int op) {
    (void)vm, (void)op;
    return -1;
}

int cc_safety_exec_heap(VirtualMachine *vm, int op) {
    (void)vm, (void)op;
    return -1;
}

int cc_safety_chkp3_dangling(VirtualMachine *vm, long long ptr) {
    (void)vm, (void)ptr;
    return 0;
}

int cc_safety_chkp3_heap(VirtualMachine *vm, long long ptr) {
    (void)vm, (void)ptr;
    return 0;
}

unsigned long long cc_safety_frame_epoch(VirtualMachine *vm) {
    (void)vm;
    return 0;
}

bool cc_safety_epoch_live(VirtualMachine *vm, long long ptr,
                          unsigned long long epoch) {
    (void)vm, (void)ptr, (void)epoch;
    return false;
}

void cc_safety_frames_unwind(VirtualMachine *vm, long long *new_bp) {
    (void)vm, (void)new_bp;
}

void cc_safety_release(VirtualMachine *vm, const HeapBlockInfo *info) {
    (void)vm, (void)info;
}

bool cc_safety_reclaim(VirtualMachine *vm) {
    (void)vm;
    return false;
}

void cc_safety_release_frame(VirtualMachine *vm, void *p) {
    (void)vm, (void)p;
}

void cc_safety_heap_destroy(VirtualMachine *vm) { (void)vm; }

void cc_safety_clear_host_args(VirtualMachine *vm, const long long *args,
                               int n) {
    (void)vm, (void)args, (void)n;
}

void cc_safety_share(VirtualMachine *vm, const void *p, size_t len) {
    (void)vm, (void)p, (void)len;
}

void cc_safety_shadow_copy(VirtualMachine *vm, void *dst, const void *src,
                           size_t len) {
    (void)vm, (void)dst, (void)src, (void)len;
}

void cc_set_native_output(VirtualMachine *vm) { (void)vm; }

int cc_write_native_c(VirtualMachine *vm, const char *path) {
    (void)vm, (void)path;
    return -1;
}

const char *cc_native_flag(VirtualMachine *vm, int index) {
    (void)vm, (void)index;
    return NULL;
}
