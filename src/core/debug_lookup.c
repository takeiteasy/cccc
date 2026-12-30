/*
 CCCC lookups every build needs: the VM address check, the source map and
 function entry search. The rest of the debugger engine is debug.c.

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.
*/

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "debug.h"

// Whether `addr` lies in a live VM segment (text, data, heap or stack).
int cc_is_valid_vm_address(VirtualMachine *vm, void *addr) {
    long long ptr = (long long)addr;
    // Text segment
    if (ptr >= (long long)vm->text_seg &&
        ptr < (long long)(vm->text_seg + vm->text_ptr + 1))
        return 1;
    // Data segment
    if (cc_data_left(vm, addr))
        return 1;
    // The running thread's thread-local variables
    if (vm->current_tls_seg && ptr >= (long long)vm->current_tls_seg &&
        ptr < (long long)(vm->current_tls_seg + vm->current_tls_size))
        return 1;
    // Heap segment
    if (ptr >= (long long)vm->heap_seg && ptr < (long long)vm->heap_end)
        return 1;
    // Stack segment: grows downward from the top of the poolsize_max-sized
    // reservation. The committed (and only ever live) range is
    // [vm->stack_base, vm->initial_sp) -- stack_base tracks vm_stack_grow's
    // downward commits (src/core/vm.c) and initial_sp is the fixed top of the
    // reservation, set identically by both vm_alloc_segments (src/core/vm.c)
    // and repl_init_stack (src/cccc/repl.c). Previously checked [stack_seg,
    // stack_seg + poolsize), the low end of the much larger poolsize_max
    // reservation, which never actually holds live stack data
    //.
    if (vm->stack_base && vm->initial_sp && ptr >= (long long)vm->stack_base &&
        ptr < (long long)vm->initial_sp)
        return 1;
    return 0;
}

// ---- Source map ----

const SourceMap *cc_source_entry(VirtualMachine *vm, Pc pc) {
    int left = 0, right = vm->dbg.source_map ? vm->dbg.source_map_count : 0;
    while (left < right) {
        int mid = left + (right - left) / 2;
        if (vm->dbg.source_map[mid].pc_offset <= (long long)pc)
            left = mid + 1;
        else
            right = mid;
    }
    return left ? &vm->dbg.source_map[left - 1] : NULL;
}

int cc_get_source_location(VirtualMachine *vm, Pc pc, File **out_file,
                           int *out_line, int *out_col) {
    const SourceMap *e = cc_source_entry(vm, pc);
    if (!e)
        return 0;
    if (out_file)
        *out_file = e->file;
    if (out_line)
        *out_line = e->line_no;
    if (out_col)
        *out_col = e->col_no;
    return 1;
}

Pc cc_find_function_entry(VirtualMachine *vm, const char *name) {
    if (!name) {
        return CCCC_INVALID_PC;
    }

    // Search through global symbols for function
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next) {
        if (fn->is_function && fn->name && strlen(fn->name) == strlen(name) &&
            strncmp(fn->name, name, strlen(name)) == 0) {
            // 0: declared, not compiled.
            if (obj_fn(fn)->code_addr > 0) {
                return (Pc)obj_fn(fn)->code_addr;
            }
        }
    }

    return CCCC_INVALID_PC;
}
