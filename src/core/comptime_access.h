#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef struct VirtualMachine VirtualMachine;

// True when `p` lies in a VM segment (host ranges do not count).
bool cccc_comptime_in_vm(VirtualMachine *vm, const void *p);

// VM-memory containment (ops.c). `p` must lie wholly inside a VM segment or a
// registered host range.
bool cccc_comptime_addr_ok(VirtualMachine *vm, const void *p, size_t n,
                           bool write);
// Bytes a library call or a bulk copy may touch from `p`: what is left of its
// heap block's requested size (0 when no live block holds it), else the rest of
// the region. Single loads and stores are only held to the region.
size_t cccc_comptime_arg_left(VirtualMachine *vm, const void *p, bool write);
bool   cccc_comptime_arg_ok(VirtualMachine *vm, const void *p, size_t n,
                            bool write);
long long cccc_comptime_cstr_len(VirtualMachine *vm, const void *p,
                                 size_t limit);
int cccc_comptime_fault(VirtualMachine *vm, const char *what, const void *p,
                        size_t n, bool write);

int cccc_comptime_abort(VirtualMachine *vm, const char *msg);
