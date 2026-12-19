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
long long cccc_comptime_cstr_len(VirtualMachine *vm, const void *p,
                                 size_t limit);
int cccc_comptime_fault(VirtualMachine *vm, const char *what, const void *p,
                        size_t n, bool write);

int cccc_comptime_abort(VirtualMachine *vm, const char *msg);
