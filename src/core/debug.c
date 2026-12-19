/*
 CCCC debugger engine: breakpoints, watchpoints, stepping, frames and the
 source map. Stops are reported through VmDebugHooks; the REPL that answers
 them is src/cccc/debugger.c.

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

#define STREQ_LIT(s, lit) (strncmp((s), (lit), sizeof(lit)) == 0)

const VmDebugHooks *cc_debug_hooks_default; // installed by the debugger UI

void cc_debug_stop(VirtualMachine *vm, const DbgStop *why) {
    if (vm->debug_hooks && vm->debug_hooks->stop)
        vm->debug_hooks->stop(vm, why);
}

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

// PC-to-symbol lookups behind __builtin_pc_function_name and
// __builtin_pc_source_location (the FFI shims live in src/cccc/debugger.c).

const char *cc_pc_to_name(VirtualMachine *vm, Pc pc) {
    if (!vm || pc == CCCC_INVALID_PC)
        return NULL;
    long long pc_offset = (long long)pc;
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next) {
        if (!fn->is_function || !obj_fn(fn)->body || !fn->name)
            continue;
        if (pc_offset >= obj_fn(fn)->code_addr && pc_offset < obj_fn(fn)->code_end_addr)
            return fn->name;
    }
    return NULL;
}

int cc_pc_to_source(VirtualMachine *vm, Pc pc, const char **out_file,
                    int *out_line) {
    if (out_file)
        *out_file = NULL;
    if (out_line)
        *out_line = 0;
    if (!vm || pc == CCCC_INVALID_PC)
        return 0;
    File *file    = NULL;
    int   line_no = 0;
    if (!cc_get_source_location(vm, pc, &file, &line_no, NULL))
        return 0;
    if (out_file)
        *out_file = file ? file->name : NULL;
    if (out_line)
        *out_line = line_no;
    return 1;
}

extern Obj *fn_canonical(Obj *fn); // codegen_regalloc.c

// The function whose body (current or replaced) contains `pc`.
Obj *cc_debug_function_at(VirtualMachine *vm, Pc pc) {
    if (!vm || pc == CCCC_INVALID_PC)
        return NULL;
    long long pc_offset = pc;
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next) {
        if (!fn->is_function || !obj_fn(fn)->body)
            continue;
        if (pc_offset >= obj_fn(fn)->code_addr && pc_offset < obj_fn(fn)->code_end_addr)
            return fn;
    }
    return NULL;
}

// ---- Call frames (bt / frame / return / restart) ----

// A frame is the root of its vm_eval when it returns to the sentinel 0 (main,
// host callbacks) or was entered by a signal handler.
static bool frame_is_root(VirtualMachine *vm, long long ret,
                                   long long *ret_slot) {
    if (ret == 0)
        return true;
    for (int i = 0; i < vm->sig_depth; i++)
        if (vm->sig_frames->frame[i].sp_at_entry == ret_slot)
            return true;
    return false;
}

static bool pc_is_entry(VirtualMachine *vm, Pc pc) {
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next)
        if (fn->is_function && obj_fn(fn)->body && obj_fn(fn)->code_addr == (long long)pc)
            return true;
    return false;
}

// Fills `out` innermost first; returns the frame count.
int cc_debug_frames(VirtualMachine *vm, DbgFrame *out, int max) {
    int        n  = 0;
    long long *bp = vm->bp;
    Pc         pc = vm->pc;
    if (!vm->initial_sp || pc == CCCC_INVALID_PC)
        return 0;

    if (pc_is_entry(vm, pc)) {
        long long ret = *vm->sp;
        out[n++]      = (DbgFrame){NULL, pc, cc_debug_function_at(vm, pc), ret};
        if (frame_is_root(vm, ret, vm->sp))
            return n;
        pc = (Pc)(ret - 1);
    }
    while (n < max && bp >= vm->sp && bp < vm->initial_sp) {
        long long ret = bp[1];
        out[n++]      = (DbgFrame){bp, pc, cc_debug_function_at(vm, pc), ret};
        if (frame_is_root(vm, ret, bp + 1))
            break;
        bp = (long long *)bp[0];
        pc = (Pc)(ret - 1);
    }
    return n;
}

// The frame `print` and symbol lookups read: the selected one. Either output
// may be NULL.
void cc_debug_active_frame(VirtualMachine *vm, long long **bp,
                           Obj **fn) {
    long long *active_bp = vm->bp;
    Obj       *active_fn = cc_debug_function_at(vm, vm->pc);
    if (vm->dbg.selected_frame > 0) {
        DbgFrame frames[DBG_MAX_FRAMES];
        int      n = cc_debug_frames(vm, frames, DBG_MAX_FRAMES);
        int      i = vm->dbg.selected_frame;
        if (i < n && frames[i].bp) {
            active_bp = frames[i].bp;
            active_fn = frames[i].fn;
        }
    }
    if (bp)
        *bp = active_bp;
    if (fn)
        *fn = active_fn;
}

void *cc_debug_symbol_address(VirtualMachine *vm, DebugSymbol *sym) {
    if (!sym)
        return NULL;
    if (sym->is_local) {
        long long *frame_bp;
        cc_debug_active_frame(vm, &frame_bp, NULL);
        void *addr = (void *)(frame_bp + sym->offset);
        if (sym->align_log)
            addr =
                (void *)cc_align_up_ll((long long)addr, 8LL << sym->align_log);
        return addr;
    }
    return (void *)(vm->data_seg + sym->offset);
}

void cc_debug_init(VirtualMachine *vm) {
    vm->flags               |= CCCC_ENABLE_DEBUGGER; // Make sure it's enabled
    vm->dbg.num_breakpoints  = 0;
    vm->dbg.num_watchpoints  = 0; // Initialize watchpoint counter
    vm->dbg.single_step      = 0;
    vm->dbg.step_over        = 0;
    vm->dbg.step_out         = 0;
    vm->dbg.step_over_return_addr = CCCC_INVALID_PC;
    vm->dbg.step_out_bp           = NULL;
    vm->dbg.debugger_attached     = 0;
    vm->dbg.dbg_frame_var         = NULL;

    // Initialize all breakpoints
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        vm->dbg.breakpoints[i].pc                  = CCCC_INVALID_PC;
        vm->dbg.breakpoints[i].enabled             = 0;
        vm->dbg.breakpoints[i].hit_count           = 0;
        vm->dbg.breakpoints[i].condition           = NULL;
        vm->dbg.breakpoints[i].cond_fn             = NULL;
        vm->dbg.breakpoints[i].cond_compile_failed = false;
    }

    // Initialize all watchpoints
    for (int i = 0; i < MAX_WATCHPOINTS; i++) {
        vm->dbg.watchpoints[i].address   = NULL;
        vm->dbg.watchpoints[i].enabled   = 0;
        vm->dbg.watchpoints[i].size      = 0;
        vm->dbg.watchpoints[i].type      = 0;
        vm->dbg.watchpoints[i].expr      = NULL;
        vm->dbg.watchpoints[i].hit_count = 0;
        vm->dbg.watchpoints[i].old_value = 0;
    }
}

int cc_add_breakpoint(VirtualMachine *vm, Pc pc) {
    for (int i = 0; i < MAX_BREAKPOINTS; i++)
        if (vm->dbg.breakpoints[i].enabled && vm->dbg.breakpoints[i].pc == pc)
            return i;
    if (vm->dbg.num_breakpoints >= MAX_BREAKPOINTS)
        return -1;

    // Find first available slot
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        if (!vm->dbg.breakpoints[i].enabled) {
            vm->dbg.breakpoints[i].pc                  = pc;
            vm->dbg.breakpoints[i].enabled             = 1;
            vm->dbg.breakpoints[i].hit_count           = 0;
            vm->dbg.breakpoints[i].condition           = NULL;
            vm->dbg.breakpoints[i].cond_fn             = NULL;
            vm->dbg.breakpoints[i].cond_compile_failed = false;
            vm->dbg.breakpoints[i].src_file            = NULL;
            vm->dbg.breakpoints[i].src_line            = 0;
            vm->dbg.breakpoints[i].func                = NULL;
            vm->dbg.num_breakpoints++;
            return i;
        }
    }

    return -1;
}

int cc_remove_breakpoint(VirtualMachine *vm, int index) {
    if (index < 0 || index >= MAX_BREAKPOINTS ||
        !vm->dbg.breakpoints[index].enabled)
        return -1;

    vm->dbg.breakpoints[index].enabled   = 0;
    vm->dbg.breakpoints[index].pc        = CCCC_INVALID_PC;
    vm->dbg.breakpoints[index].hit_count = 0;
    if (vm->dbg.breakpoints[index].condition) {
        free(vm->dbg.breakpoints[index].condition);
        vm->dbg.breakpoints[index].condition = NULL;
    }
    if (vm->debug_hooks && vm->debug_hooks->drop_condition)
        vm->debug_hooks->drop_condition(vm, vm->dbg.breakpoints[index].cond_fn);
    vm->dbg.breakpoints[index].cond_fn             = NULL;
    vm->dbg.breakpoints[index].cond_compile_failed = false;
    free(vm->dbg.breakpoints[index].func);
    vm->dbg.breakpoints[index].func     = NULL;
    vm->dbg.breakpoints[index].src_file = NULL;
    vm->dbg.num_breakpoints--;
    return 0;
}

// The breakpoint at vm->pc whose condition holds, or -1. A condition needs
// the UI's condition hook; without one it never holds.
int cc_debug_check_breakpoint(VirtualMachine *vm) {
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        Breakpoint *bp = &vm->dbg.breakpoints[i];
        if (!bp->enabled || bp->pc != vm->pc)
            continue;
        if (bp->condition &&
            !(vm->debug_hooks && vm->debug_hooks->condition &&
              vm->debug_hooks->condition(vm, bp)))
            continue;
        bp->hit_count++;
        return i;
    }
    return -1;
}

// Runs the program from main, stopping at its entry first.
int cc_debug_run(VirtualMachine *vm) {
    Obj *main_fn = NULL;
    for (Obj *obj = vm->compiler.globals; obj; obj = obj->next) {
        if (obj->is_function && obj->name && STREQ_LIT(obj->name, "main")) {
            main_fn = obj;
            break;
        }
    }

    if (!main_fn) {
        fprintf(stderr, "error: main function not found\n");
        return -1;
    }
    // cc_run_at has set up the stack, registers and sentinel return address.
    vm->pc = (Pc)obj_fn(main_fn)->code_addr;
    cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_ENTRY});
    return vm_eval(vm);
}

// ---- Source map ----

int cc_get_source_location(VirtualMachine *vm, Pc pc, File **out_file,
                           int *out_line, int *out_col) {
    if (!vm->dbg.source_map || vm->dbg.source_map_count == 0) {
        return 0;
    }

    long long pc_offset = pc;

    // Binary search for the source mapping
    // Find the largest offset <= pc_offset
    int left     = 0;
    int right    = vm->dbg.source_map_count - 1;
    int best_idx = -1;

    while (left <= right) {
        int mid = left + (right - left) / 2;
        if (vm->dbg.source_map[mid].pc_offset <= pc_offset) {
            best_idx = mid;
            left     = mid + 1;
        } else {
            right = mid - 1;
        }
    }

    if (best_idx == -1) {
        return 0; // No mapping found
    }

    // Return the found mapping
    if (out_file) {
        *out_file = vm->dbg.source_map[best_idx].file;
    }
    if (out_line) {
        *out_line = vm->dbg.source_map[best_idx].line_no;
    }
    if (out_col) {
        *out_col = vm->dbg.source_map[best_idx].col_no;
    }

    return 1;
}

Pc cc_find_pc_for_source(VirtualMachine *vm, File *file, int line) {
    if (!(vm->flags & CCCC_ENABLE_DEBUGGER) || !vm->dbg.source_index ||
        vm->dbg.source_index_count == 0) {
        return CCCC_INVALID_PC;
    }

    // When file is NULL (search any file), linear scan through the deduplicated
    // index — still faster than scanning the full source_map.
    if (!file) {
        for (int i = 0; i < vm->dbg.source_index_count; i++) {
            if (vm->dbg.source_index[i].line_no == line)
                return vm->dbg.source_index[i].first_pc;
        }
        return CCCC_INVALID_PC;
    }

    // Binary search by (file, line_no) in the sorted source_index
    uintptr_t ufile = (uintptr_t)file;
    int       left  = 0;
    int       right = vm->dbg.source_index_count - 1;

    while (left <= right) {
        int          mid   = left + (right - left) / 2;
        SourceIndex *entry = &vm->dbg.source_index[mid];

        if (entry->file == file && entry->line_no == line)
            return entry->first_pc;

        if ((uintptr_t)entry->file < ufile ||
            ((uintptr_t)entry->file == ufile && entry->line_no < line)) {
            left = mid + 1;
        } else {
            right = mid - 1;
        }
    }

    return CCCC_INVALID_PC;
}

Pc cc_find_function_entry(VirtualMachine *vm, const char *name) {
    if (!name) {
        return CCCC_INVALID_PC;
    }

    // Search through global symbols for function
    for (Obj *fn = vm->compiler.globals; fn; fn = fn->next) {
        if (fn->is_function && fn->name && strlen(fn->name) == strlen(name) &&
            strncmp(fn->name, name, strlen(name)) == 0) {
            if (obj_fn(fn)->code_addr >= 0) {
                return (Pc)obj_fn(fn)->code_addr;
            }
        }
    }

    return CCCC_INVALID_PC;
}

DebugSymbol *cc_lookup_symbol(VirtualMachine *vm, const char *name) {
    if (!(vm->flags & CCCC_ENABLE_DEBUGGER) || !name) {
        return NULL;
    }

    Obj *current_fn;
    cc_debug_active_frame(vm, NULL, &current_fn);

    // Search locals in the current function first.
    for (int i = vm->dbg.num_debug_symbols - 1; i >= 0; i--) {
        if (vm->dbg.debug_symbols[i].name &&
            vm->dbg.debug_symbols[i].is_local &&
            vm->dbg.debug_symbols[i].owner_fn == current_fn &&
            strlen(vm->dbg.debug_symbols[i].name) == strlen(name) &&
            strncmp(vm->dbg.debug_symbols[i].name, name, strlen(name)) == 0) {
            return &vm->dbg.debug_symbols[i];
        }
    }

    // Then fall back to globals.
    for (int i = vm->dbg.num_debug_symbols - 1; i >= 0; i--) {
        if (vm->dbg.debug_symbols[i].name &&
            !vm->dbg.debug_symbols[i].is_local &&
            strlen(vm->dbg.debug_symbols[i].name) == strlen(name) &&
            strncmp(vm->dbg.debug_symbols[i].name, name, strlen(name)) == 0) {
            return &vm->dbg.debug_symbols[i];
        }
    }

    return NULL;
}

// Runs a compiled wrapper once on the paused program. Unlike
// cc_expr_exec_wrapper (the REPL's variant), it keeps vm->sp/vm->bp, which
// hold the paused program's stack, and pushes a return sentinel below vm->sp
// as a nested call does.
int cc_debug_run_wrapper(VirtualMachine *vm, Obj *fn, long long *ival,
                         double *fval, const long long *a0) {
    long long saved_regs[NUM_REGS];
    FReg      saved_fregs[NUM_REGS];
    memcpy(saved_regs, vm->regs, sizeof(saved_regs));
    memcpy(saved_fregs, vm->fregs, sizeof(saved_fregs));
    Pc         saved_pc                     = vm->pc;
    long long *saved_bp                     = vm->bp;
    long long *saved_sp                     = vm->sp;
    uint32_t   saved_flags                  = vm->flags;
    int        saved_single_step            = vm->dbg.single_step;
    int        saved_step_over              = vm->dbg.step_over;
    int        saved_step_out               = vm->dbg.step_out;
    Pc         saved_step_over_return_addr  = vm->dbg.step_over_return_addr;
    long long *saved_step_out_bp            = vm->dbg.step_out_bp;
    int        saved_debugger_attached      = vm->dbg.debugger_attached;

    // Wrapper code reads raw addresses in frames the program still owns, which
    // carry no live epoch tag.
    vm->flags &= ~(CCCC_ENABLE_DEBUGGER | CCCC_DANGLING_DETECT);
    vm->dbg.single_step                     = 0;
    vm->dbg.step_over                       = 0;
    vm->dbg.step_out                        = 0;
    vm->dbg.debugger_attached               = 0;
    if (a0)
        vm->regs[REG_A0] = *a0;
    *--vm->sp      = 0; // sentinel return address
    vm->pc         = (Pc)obj_fn(fn)->code_addr;
    // vm_eval returns the wrapper's value on success, so a negative value is
    // indistinguishable from an error code; a completed run leaves pc invalid.
    vm->dbg.cond_depth++;
    vm_eval(vm);
    vm->dbg.cond_depth--;
    int rc = vm->pc == CCCC_INVALID_PC ? 0 : -1;
    *ival  = vm->regs[REG_A0];
    *fval  = vm->fregs[FREG_A0].f64;

    memcpy(vm->regs, saved_regs, sizeof(saved_regs));
    memcpy(vm->fregs, saved_fregs, sizeof(saved_fregs));
    vm->pc                        = saved_pc;
    vm->bp                        = saved_bp;
    vm->sp                        = saved_sp;
    vm->flags                     = saved_flags;
    vm->dbg.single_step           = saved_single_step;
    vm->dbg.step_over             = saved_step_over;
    vm->dbg.step_out              = saved_step_out;
    vm->dbg.step_over_return_addr = saved_step_over_return_addr;
    vm->dbg.step_out_bp           = saved_step_out_bp;
    vm->dbg.debugger_attached     = saved_debugger_attached;

    cc_code_retry_dead(vm);
    return rc;
}

// ---- Frame control: return / restart ----

bool cc_debug_can_resume(VirtualMachine *vm, const char *what) {
    if (vm->dbg.host_fault_signal) {
        fprintf(stderr,
                "error: cannot %s after a host fault; execution cannot "
                "resume\n",
                what);
        return false;
    }
    return true;
}

int cc_debug_frame_at(VirtualMachine *vm, int frame, DbgFrame *out) {
    DbgFrame frames[DBG_MAX_FRAMES];
    int      n = cc_debug_frames(vm, frames, DBG_MAX_FRAMES);
    if (frame < 0 || frame >= n) {
        fprintf(stderr, "error: no frame %d (%d frames)\n", frame, n);
        return -1;
    }
    *out = frames[frame];
    return 0;
}

// A [[cleanup]] handler a popped frame still owes.
typedef struct {
    Obj       *var;
    Obj       *fn; // function whose frame owes it
    long long *bp;
} DbgOwed;

extern int ffi_index_for_callee(VirtualMachine *vm, Obj *callee);
extern int local_align_log(Obj *var); // codegen_emit.c

// Handlers owed by frames 0..last_frame, innermost frame first and latest
// declared first within a frame. A frame is owed those whose range covers the
// pc it resumes at: its own pc, or the instruction after the call it is in.
static DbgOwed *collect_owed(VirtualMachine *vm,
                                      const DbgFrame *frames, int n,
                                      int last_frame, int *count) {
    DbgOwed *owed = NULL;
    int      len = 0, cap = 0;
    for (int i = 0; i <= last_frame && i < n; i++) {
        if (!frames[i].fn || !frames[i].bp)
            continue;
        long long pc    = i == 0 ? frames[i].pc : (long long)frames[i].pc + 1;
        int       first = len;
        for (CleanupRange *r = obj_attr(frames[i].fn)->cleanup_ranges; r; r = r->next) {
            if (pc < r->start || (r->end >= 0 && pc >= r->end))
                continue;
            if (len == cap) {
                cap  = cap ? cap * 2 : 8;
                owed = realloc(owed, (size_t)cap * sizeof(*owed));
            }
            DbgOwed o = {r->var, frames[i].fn, frames[i].bp};
            int     j = len++;
            while (j > first &&
                   obj_attr(owed[j - 1].var)->cleanup_seq < obj_attr(o.var)->cleanup_seq) {
                owed[j] = owed[j - 1];
                j--;
            }
            owed[j] = o;
        }
    }
    *count = len;
    return owed;
}

static Obj *handler_definition(VirtualMachine *vm, Obj *handler) {
    if (obj_fn(handler)->body)
        return fn_canonical(handler);
    for (Obj *g = vm->compiler.globals; g; g = g->next)
        if (g->is_function && obj_fn(g)->body && !strcmp(g->name, handler->name))
            return fn_canonical(g);
    return NULL;
}

// Runs one handler on its variable, as the frame's own exit code would.
static int run_owed(VirtualMachine *vm, const DbgOwed *o) {
    Obj  *var       = o->var;
    void *addr      = o->bp + var->offset;
    int   align_log = local_align_log(var);
    if (align_log)
        addr = (void *)cc_align_up_ll((long long)addr, 8LL << align_log);
    if (var->ty->kind == TY_VLA || var->is_block_var)
        addr = *(void **)addr;
    long long arg = (long long)addr;

    int       ffi = ffi_index_for_callee(vm, obj_attr(var)->cleanup_fn);
    if (ffi >= 0) {
        long long ignored;
        return cccc_call_guest_callback(vm, CCCC_FFI_TOKEN_BASE - ffi, &arg, 1,
                                        &ignored);
    }
    Obj *def = handler_definition(vm, obj_attr(var)->cleanup_fn);
    if (!def)
        return -1;
    long long ival;
    double    fval;
    int rc = cc_debug_run_wrapper(vm, def, &ival, &fval, &arg);
    return rc;
}

// Frames 0..last_frame are about to be popped. Runs the handlers they owe, or
// with `run` false says which functions skip any. A failing handler stops the
// pop.
int cc_debug_finish_frames(VirtualMachine *vm, int last_frame, bool run) {
    DbgFrame frames[DBG_MAX_FRAMES];
    int      n     = cc_debug_frames(vm, frames, DBG_MAX_FRAMES);
    int      count = 0;
    DbgOwed *owed  = collect_owed(vm, frames, n, last_frame, &count);
    int      rc    = 0;
    for (int i = 0; i < count; i++) {
        if (!run) {
            if (i == 0 || owed[i].bp != owed[i - 1].bp)
                fprintf(stderr, "warning: skipped [[cleanup]] handlers in %s\n",
                        owed[i].fn->name);
            continue;
        }
        if (run_owed(vm, &owed[i]) < 0) {
            fprintf(stderr,
                    "error: [[cleanup]] handler %s for '%s' in %s failed; "
                    "frame not popped\n",
                    obj_attr(owed[i].var)->cleanup_fn->name, owed[i].var->name,
                    owed[i].fn->name);
            rc = -1;
            break;
        }
    }
    free(owed);
    return rc;
}

int cc_debug_frame_count(VirtualMachine *vm) {
    DbgFrame frames[DBG_MAX_FRAMES];
    return cc_debug_frames(vm, frames, DBG_MAX_FRAMES);
}

int cc_debug_select_frame(VirtualMachine *vm, int frame) {
    DbgFrame f;
    if (cc_debug_frame_at(vm, frame, &f))
        return -1;
    vm->dbg.selected_frame = frame;
    return 0;
}

int cc_debug_restart(VirtualMachine *vm, int frame, bool run_cleanups) {
    if (!cc_debug_can_resume(vm, "restart"))
        return -1;
    DbgFrame f;
    if (cc_debug_frame_at(vm, frame, &f))
        return -1;
    if (!f.fn) {
        fprintf(stderr, "error: frame %d is not in a known function\n", frame);
        return -1;
    }
    if (f.bp &&
        (!vm->dbg.frame_records_on || !cc_find_frame_record(vm, f.bp))) {
        fprintf(stderr,
                "error: restart needs -g: frame %d has no entry snapshot\n",
                frame);
        return -1;
    }

    if (cc_debug_finish_frames(vm, frame, run_cleanups))
        return -1;
    vm->dbg.pending_op    = CC_FRAME_OP_RESTART;
    vm->dbg.pending_bp    = f.bp;
    vm->dbg.pending_entry = (Pc)obj_fn(fn_canonical(f.fn))->code_addr;
    return 0;
}

// ---- Watchpoints ----

int cc_add_watchpoint(VirtualMachine *vm, void *address, int size, int type,
                      const char *expr) {
    for (int i = 0; i < MAX_WATCHPOINTS; i++) {
        if (!vm->dbg.watchpoints[i].enabled) {
            vm->dbg.watchpoints[i].address = address;
            vm->dbg.watchpoints[i].size    = size;
            vm->dbg.watchpoints[i].type    = type;
            switch (size) {
                case 1:
                    vm->dbg.watchpoints[i].old_value = *(char *)address;
                    break;
                case 2:
                    vm->dbg.watchpoints[i].old_value = *(short *)address;
                    break;
                case 4:
                    vm->dbg.watchpoints[i].old_value = *(int *)address;
                    break;
                case 8:
                    vm->dbg.watchpoints[i].old_value = *(long long *)address;
                    break;
                default:
                    vm->dbg.watchpoints[i].old_value = 0;
                    break;
            }
            vm->dbg.watchpoints[i].expr      = expr ? strdup(expr) : NULL;
            vm->dbg.watchpoints[i].enabled   = 1;
            vm->dbg.watchpoints[i].hit_count = 0;
            vm->dbg.num_watchpoints++;
            return i;
        }
    }

    return -1;
}

// Stops at the first watchpoint the access triggers; returns its index, or -1.
int cc_debug_check_watchpoint(VirtualMachine *vm, void *addr, int size,
                              int access_type) {
    if (!vm || !(vm->flags & CCCC_ENABLE_DEBUGGER) ||
        vm->dbg.num_watchpoints == 0 || !addr) {
        return -1;
    }

    // Don't check watchpoints if we're already in the debugger REPL
    if (vm->dbg.debugger_attached) {
        return -1;
    }

    // Don't check if VM isn't fully initialized (pc, bp, sp should be valid)
    if (vm->pc == CCCC_INVALID_PC || !vm->bp || !vm->sp || !vm->text_seg) {
        return -1;
    }

    for (int i = 0; i < MAX_WATCHPOINTS; i++) {
        if (!vm->dbg.watchpoints[i].enabled) {
            continue;
        }

        Watchpoint *wp = &vm->dbg.watchpoints[i];

        // Check if the access overlaps with this watchpoint
        // Watchpoint range: [wp->address, wp->address + wp->size)
        // Access range: [addr, addr + size)
        long long wp_start     = (long long)wp->address;
        long long wp_end       = wp_start + wp->size;
        long long access_start = (long long)addr;
        long long access_end   = access_start + size;

        // Check for overlap
        if (access_start >= wp_end || access_end <= wp_start) {
            continue; // No overlap
        }

        // Check if this watchpoint type matches the access type
        if ((wp->type & access_type) == 0) {
            continue; // Type doesn't match
        }

        // If this is a WATCH_CHANGE watchpoint, check if value changed
        if ((wp->type & WATCH_CHANGE) && (access_type & WATCH_WRITE)) {
            // Read current value
            long long current_value = 0;
            switch (wp->size) {
                case 1:
                    current_value = *(char *)wp->address;
                    break;
                case 2:
                    current_value = *(short *)wp->address;
                    break;
                case 4:
                    current_value = *(int *)wp->address;
                    break;
                case 8:
                    current_value = *(long long *)wp->address;
                    break;
                default:
                    current_value = *(long long *)wp->address;
                    break;
            }

            // Check if value changed
            if (current_value == wp->old_value) {
                continue; // Value didn't change, don't trigger
            }

            // Update old value for next check
            wp->old_value = current_value;
        }

        // Watchpoint triggered!
        wp->hit_count++;

        cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_WATCH,
                                     .index  = i,
                                     .access = access_type,
                                     .addr   = addr});
        return i;
    }

    return -1;
}
