#pragma once

#include "common.h"
#include "bytecode.h"

//
// debug.c: the debugger engine
//

#define DBG_MAX_FRAMES 1024

typedef struct {
    long long *bp;  // NULL: function paused at its entry, frame not created yet
    Pc         pc;  // outer frames: the call instruction
    Obj       *fn;
    long long  ret; // return address (0 at the root of a vm_eval)
} DbgFrame;

void  cc_debug_init(VirtualMachine *vm);
void  cc_debug_stop(VirtualMachine *vm, const DbgStop *why);
int   cc_debug_run(VirtualMachine *vm);
// Resumes to `kind`, which for DBG_STEP_OUT leaves frame `frame`.
void  cc_debug_step(VirtualMachine *vm, DbgStepKind kind, int frame);
// Whether the program is where the step goes; asked before each instruction.
bool  cc_debug_step_done(VirtualMachine *vm);
int   cc_debug_check_breakpoint(VirtualMachine *vm);
// Finds what the last instruction did to watched memory, as the watchpoints'
// `hit`; false if nothing. `ran` is that instruction, if known.
bool  cc_debug_check_watchpoints(VirtualMachine *vm, Pc ran);
// Notes an access for the watchpoints that ask for reads or for every write.
void  cc_debug_watch_access(VirtualMachine *vm, const void *addr, size_t size,
                            int access);
// Takes the watched memory as it is now, except where a hit is unreported.
void  cc_debug_refresh_watchpoints(VirtualMachine *vm);
void  cc_debug_clear_watchpoints(VirtualMachine *vm);
// The watchpoint ends with frame `f`, or with none if NULL.
void  cc_debug_watch_scope(VirtualMachine *vm, int index, const DbgFrame *f);
// Every frame up to the one with this return slot is gone. Unless the code
// around them `resumes`, their watchpoints go now.
void  cc_debug_frames_ended(VirtualMachine *vm, long long *slot, bool resumes);
// The memory (a stack, or a thread's TLS) is about to be freed.
void  cc_debug_forget_memory(VirtualMachine *vm, const void *base, size_t size);
Obj  *cc_debug_function_at(VirtualMachine *vm, Pc pc);
// The source map entry that covers `pc`, or NULL.
const SourceMap *cc_source_entry(VirtualMachine *vm, Pc pc);
// `pc`, or the instruction after it if it sets up a function's frame.
Pc    cc_debug_body_pc(VirtualMachine *vm, Pc pc);
// False at a function's entry, where vm->bp is still the caller's.
bool  cc_debug_has_frame(VirtualMachine *vm);
int   cc_debug_frames(VirtualMachine *vm, DbgFrame *out, int max);
// Frame `frame`, or -1 with a diagnostic on stderr.
int   cc_debug_frame_at(VirtualMachine *vm, int frame, DbgFrame *out);
// The selected frame's bp and function; either output may be NULL.
void  cc_debug_active_frame(VirtualMachine *vm, long long **bp, Obj **fn);

// Chooses among same-named globals of a build of several files, offered newest
// first: one of file `from`, then an external one, then another file's static,
// which is ambiguous if several files have one.
typedef struct {
    int  from;
    Obj *obj;
    int  rank, input;
    bool ambiguous;
} DbgPick;
bool  cc_debug_pick(VirtualMachine *vm, DbgPick *p, Obj *obj); // now chosen
int   cc_debug_input_of(VirtualMachine *vm, const Obj *obj);
void *cc_debug_symbol_address(VirtualMachine *vm, DebugSymbol *sym);
// False, with a diagnostic, once a host fault has ended execution.
bool  cc_debug_can_resume(VirtualMachine *vm, const char *what);
int   cc_debug_run_wrapper(VirtualMachine *vm, Obj *fn, long long *ival,
                           double *fval, const long long *args, int nargs);
// Runs the [[cleanup]] handlers frames 0..last_frame owe (or, with `run`
// false, warns about them); -1 when one fails.
int   cc_debug_finish_frames(VirtualMachine *vm, int last_frame, bool run);
// Text, data, heap or stack: the bounds dump.c checks before dereferencing.
int   cc_is_valid_vm_address(VirtualMachine *vm, void *addr);
bool  cc_pc_in_replaced_body(VirtualMachine *vm, Pc pc);
void  cc_build_source_index(VirtualMachine *vm);
FrameRecord *cc_find_frame_record(VirtualMachine *vm, long long *bp);
void  cc_apply_frame_op(VirtualMachine *vm);

// A safe-point request (--watch reload): set from any thread or a signal
// handler; the dispatch loop runs the safe_point hook.
extern volatile sig_atomic_t cc_safe_point_pending;
