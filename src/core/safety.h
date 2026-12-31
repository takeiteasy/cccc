#pragma once

#include "common.h"
#include "bytecode.h"
#include "vm_runtime.h"

// safety.c: detector names and the -0..-3 levels.
// The bits of detector `name` (`-` and `_` alike) or of a group such as
// `pointers`; false for an unknown name.
bool cc_safety_name_bits(const char *name, size_t len, bool on,
                         uint32_t *bits);
// What level 0..3 turns on, the VM heap included (0 for level 0).
uint32_t cc_safety_level_bits(int level);
// Applies a `--safety=` list ("uaf,-leaks") to *flags and adds the bits it
// names to *named (may be NULL). On an unknown name, copies it to `bad`.
bool cc_safety_apply_list(const char *list, uint32_t *flags, uint32_t *named,
                          char *bad, size_t bad_size);
// The name of the single-detector bit `bit`, or NULL.
// Stack-side handlers (src/core/safety_stack.c).
int  cc_safety_chkp3_dangling(VirtualMachine *vm, long long ptr);
unsigned long long cc_safety_frame_epoch(VirtualMachine *vm);
bool cc_safety_epoch_live(VirtualMachine *vm, long long ptr,
                          unsigned long long epoch);
void cc_safety_frames_unwind(VirtualMachine *vm, long long *new_bp);
int  cc_safety_exec(VirtualMachine *vm, int op);
// Heap-side handlers (src/core/safety_heap.c).
int  cc_safety_exec_heap(VirtualMachine *vm, int op);
int  cc_safety_chkp3_heap(VirtualMachine *vm, long long ptr);
void cc_safety_release(VirtualMachine *vm, const HeapBlockInfo *info);
bool cc_safety_reclaim(VirtualMachine *vm);
void cc_safety_release_frame(VirtualMachine *vm, void *p);
void cc_safety_heap_destroy(VirtualMachine *vm);
void cc_safety_clear_host_args(VirtualMachine *vm, const long long *args, int n);
void cc_safety_share(VirtualMachine *vm, const void *p, size_t len);
void cc_safety_shadow_copy(VirtualMachine *vm, void *dst, const void *src,
                           size_t len);
