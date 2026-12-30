#pragma once

#include "common.h"
#include "bytecode.h"

//
// vm_mem.c - Virtual memory reserve/commit for VM segments
//

// Reserve a virtual range of 'bytes' bytes (no physical pages committed).
// Returns NULL on failure.
void *cccc_vm_reserve(size_t bytes);

// Commit 'len' bytes at offset 'off' from 'base'.  Pages are zero-filled by
// the OS.  'off' and 'len' are rounded to the system page size internally.
// Returns 0 on success, -1 on failure.
int cccc_vm_commit(void *base, size_t off, size_t len);

// Release a virtual range previously returned by cccc_vm_reserve.
void cccc_vm_release(void *base, size_t bytes);

//
// vm.c - Segment allocation / growth helpers (used by codegen, ops, reflect)
//

// Allocate (reserve + initial commit) all four VM segments using poolsize /
// poolsize_max from the CCCC struct.  Initialises all derived segment pointers.
void vm_alloc_segments(VirtualMachine *vm);

// Ensure the text segment has at least 'num_words' words committed.
// Returns 0 on success, -1 when the reservation cap is reached.
int vm_text_ensure_count(VirtualMachine *vm, Pc num_words);

// Ensure 'needed' more bytes are available in the data segment starting from
// the current data_ptr.  Returns 0 on success, -1 at cap.
int vm_data_ensure(VirtualMachine *vm, long long needed);

// Copy the thread-local variables added since the last sync into the main
// thread's segment. The segment never moves.
void cc_tls_sync(VirtualMachine *vm);

// Lays out a comptime-program thread-local in the comptime TLS template.
void cc_comptime_tls_alloc(VirtualMachine *vm, Obj *var);

// Bytes from `p` to the end of the data holding it (the emitted segment, or its
// headroom slot), or 0 when `p` is in neither.
size_t cc_data_left(const VirtualMachine *vm, const void *p);

// Give back the thread-local bytes and headroom slots a refused unit added.
void cc_storage_rollback(VirtualMachine *vm, size_t tls_size, int slots);

// Report a use of `var`, declared incomplete earlier, that cannot be given the
// size its type now has.
_Noreturn void cc_unsized_error(VirtualMachine *vm, Token *tok, Obj *var);

// The VM heap allocator (heap_alloc.c). Its bookkeeping is in host memory, so
// nothing guest code writes can reach it.
typedef struct {
    char     *base;      // start of the block
    size_t    size;      // bytes the block holds
    size_t    requested; // bytes the allocation asked for
    int       kind;      // AllocKind
    bool      canary;    // a rear canary follows the requested bytes
    bool      freed;     // released, but kept out of reuse (uaf)
    bool      comptime;  // allocated while compiling, so not the program's
    long long pc;        // text offset of the allocating instruction
} HeapBlockInfo;

// An allocator over `bytes` at `base`, or NULL when out of host memory.
HeapAlloc *heap_alloc_create(char *base, size_t bytes);
void       heap_alloc_destroy(HeapAlloc *a);
// A block of `bytes`, 16-byte aligned or `align` (a power of two), or NULL
// when the heap has no run that large.
void *heap_alloc_alloc(HeapAlloc *a, size_t bytes, size_t align, int kind,
                       long long pc);
// False when `p` is not the start of a live block.
bool heap_alloc_free(HeapAlloc *a, void *p);
// The live block containing `p`, interior pointers included.
bool heap_alloc_find(HeapAlloc *a, const void *p, HeapBlockInfo *out);
// Keeps the block and records `bytes` as its size when it fits.
bool heap_alloc_resize(HeapAlloc *a, void *p, size_t bytes);
// Records that the live block at `p` carries a rear canary.
void heap_alloc_set_canary(HeapAlloc *a, void *p, bool on);
// Marks the live block at `p` released by the program, yet still owned.
void heap_alloc_set_freed(HeapAlloc *a, void *p);
// Marks the live block at `p` as allocated while compiling.
void heap_alloc_set_comptime(HeapAlloc *a, void *p);
// Calls `fn` for every live block, lowest address first.
void heap_alloc_each(HeapAlloc *a, void (*fn)(const HeapBlockInfo *, void *),
                     void *user);

// Grow the stack segment downward to accommodate 'slots_needed' more slots
// below the current stack_base.  Updates stack_base on success.
// Returns 0 on success, -1 when the reservation floor is reached.
int vm_stack_grow(VirtualMachine *vm, int slots_needed);

#define STACK_GUARD_SIZE 16

static inline void cc_update_trace_memory(VirtualMachine *vm) {
    vm->trace_memory = vm->race_on || vm->dbg.watch_accesses;
}

// Prints part of a fault report: to stdout (`cc_report_err`: stderr), or, for a
// VM made with cc_new, into the text cc_fault_message returns.
__attribute__((cold, noinline, format(printf, 2, 3))) void
cc_report(VirtualMachine *vm, const char *fmt, ...);
__attribute__((cold, noinline, format(printf, 2, 3))) void
cc_report_err(VirtualMachine *vm, const char *fmt, ...);

static inline int check_stack_overflow(VirtualMachine *vm, int slots_needed) {
    if (vm->sp - slots_needed - STACK_GUARD_SIZE < vm->stack_base) {
        if (vm_stack_grow(vm, slots_needed + STACK_GUARD_SIZE) == 0)
            return 0;
        cc_report(vm, "\n========== STACK OVERFLOW ==========\n");
        cc_report(vm, "Stack space exhausted\n");
        cc_report(vm, "Requested:  %d slots (%d bytes)\n", slots_needed,
                  slots_needed * (int)sizeof(long long));
        cc_report(vm, "Available:  %ld slots (%ld bytes)\n",
                  (long)(vm->sp - vm->stack_base),
                  (long)(vm->sp - vm->stack_base) * (long)sizeof(long long));
        cc_report(vm, "PC:         %u\n", vm->pc);
        cc_report(vm, "====================================\n");
        return -1;
    }
    return 0;
}

long long cccc_rt_dlopen(VirtualMachine *vm, const char *path, int mode);
long long cccc_rt_dlsym(VirtualMachine *vm, long long handle_token,
                        const char *symbol);
long long cccc_rt_dlclose(VirtualMachine *vm, long long handle_token);
long long cccc_rt_dlerror(VirtualMachine *vm);
int cccc_ffi_name_in_list(char **list, int count, const char *name);
DynamicSymbol *cccc_find_dynamic_symbol(VirtualMachine *vm, long long token);
// Describes the by-value structs a call through `fn_ty` with `args` moves;
// returns the 1-based index into compiler.ffi_sigs, or 0 when there are none.
int cc_ffi_sig_for_call(VirtualMachine *vm, Type *fn_ty, Node *args);
// Warns for each argument that converts a function's address to a type other
// than a function pointer, which reaches host function `callee` uncallable.
void cc_ffi_warn_converted_functions(VirtualMachine *vm, Node *args,
                                     const char *callee);

// A cif prepared once per call shape. `pad_before[i]` (NULL when `npad` is 0)
// puts a dummy word ahead of argument i; see ffi_cif_cache.c.
typedef struct {
    ffi_cif    cif;
    ffi_type **arg_types;
    bool      *pad_before;
    int        npad;
    bool       needs_ld_scratch;
} FfiCifEntry;

// NULL after reporting a prep failure. The caller holds the GIL.
FfiCifEntry *cc_ffi_cif_get(VirtualMachine *vm, int nargs, int nfixed,
                            int is_variadic, uint64_t double_mask,
                            uint64_t float_mask, int returns_double,
                            int returns_float, const FfiSig *sig);
void cc_ffi_cif_cache_free(VirtualMachine *vm);

// The host pointer for a value passed where a host function takes `proto`: a
// guest function becomes a closure, a token its host address, anything else
// passes through. Returns -1 after reporting a refusal. The caller holds the
// GIL.
int cc_ffi_callback_arg(VirtualMachine *vm, long long value,
                        const FfiCallback *proto, const char *passed_to,
                        void **out);
// The guest function value a closure's code address wraps, else `value`.
long long cc_ffi_closure_guest_fn(VirtualMachine *vm, long long value);
// The entry of the guest function `value` names, a byte offset or a closure
// handed back by the host; CCCC_INVALID_PC for anything else.
Pc cc_guest_fn_entry(VirtualMachine *vm, long long value);
// Retires the VM's closures, waiting up to CCCC_ENDED_GRACE_MS for callbacks
// still running on other threads; a later call of one never enters the VM.
void cc_ffi_closures_free(VirtualMachine *vm);
// Counts a host thread into the VM from outside it, so teardown waits for it;
// NULL once teardown has begun.
typedef struct CallbackGate CallbackGate;
CallbackGate *cc_ffi_gate_enter(VirtualMachine *vm);
void          cc_ffi_gate_leave(CallbackGate *gate);
bool          cc_ffi_gate_closed(CallbackGate *gate);
// How long teardown waits for a thread still running, or blocked, in the VM.
#define CCCC_ENDED_GRACE_MS 200

// `release_gil` marks a function from a host library (-l, dlsym), called
// without the GIL so the library's threads can call back meanwhile.
// `verdict` caches the policy's view of the callee (NULL works it out).
int cccc_call_native_function(VirtualMachine *vm, void *func_ptr,
                              const char *name, long long *args,
                              int actual_nargs, uint64_t double_arg_mask,
                              uint64_t float_arg_mask, int returns_double,
                              int returns_float, int is_variadic,
                              int num_fixed_args, const FfiSig *sig,
                              bool release_gil, FfiVerdict *verdict);
VirtualMachine *cccc_current_ffi_vm(void);
void cccc_ffi_vm_reset(void);

// Synchronously call a guest function-pointer VALUE (a byte offset into
// vm->text_seg, or an FFI token for a registered host function taken as a
// value) from host code running inside a native call on this thread with the
// GIL held: qsort/bsearch comparators, call_once and TSS destructors, and the
// ffi_closure trampolines of ffi_closure.c. Not for an async signal handler
// or a context with no live vm_eval on the C stack; after cc_run_at(main) has
// returned, run the handler with cc_run_at/cc_run_at1 instead.
//
// cccc_call_guest_callback takes up to 8 integer/pointer arguments and
// returns REG_A0 in *out_ival. Both return -1 when fn_value is not callable
// or the guest function faults; after a fault the thread unwinds (host.h).
void cccc_msan_unpoison_callback_args(const long long *args, int nargs);
// Marks host-written memory as initialised for MSan.
void cccc_msan_unpoison(const void *p, size_t size);
int cccc_call_guest_callback(VirtualMachine *vm, long long fn_value,
                             const long long *args, int nargs,
                             long long *out_ival);

// A guest function (fn_value a byte offset) with any scalar arguments. The
// integer return is REG_A0, the float return FREG_A0 widened to double.
int cccc_call_guest_function(VirtualMachine *vm, long long fn_value,
                             const CcArgs *a, long long *out_ival,
                             double *out_fval);

// Runs `entry` as a complete, non-nested top-level VM execution cycle (same
// machinery as cc_run_at) with a single pointer argument in REG_A0 --
// i.e. matching a void (*)(void *) signature. cccc_thrd_finish_main
// (stdlib/threads.c) runs main's tss destructors with it, in a
// post-GIL-release context where cccc_call_guest_callback above cannot be
// used. See its definition in vm.c for the full rationale.
int cc_run_at1(VirtualMachine *vm, Pc entry, void *arg);

// How a top-level run ended, read before the GIL is released: afterwards
// another thread's state may be in the VM. A caller expecting a struct gives
// `struct_out` and `struct_size`; it is filled when the run returned.
typedef struct {
    long long   ival;
    double      fval;
    bool        returned; // reached the entry function's own return
    bool        fault;
    const char *fault_op;
    Pc          fault_pc;
    int         host_signal;
    void       *struct_out;
    size_t      struct_size;
} CcRunResult;
int cc_run_at_result(VirtualMachine *vm, Pc entry, int argc, char **argv,
                     CcRunResult *result);

// For cc_run, between main's return and the atexit handlers. If main ended with
// thrd_exit or pthread_exit, runs its tss destructors and waits for the other
// threads.
void cccc_thrd_finish_main(VirtualMachine *vm);

// VM-heap-aware allocator primitives (ops.c, part of vm.c's translation
// unit) -- back both the MALC/MALCA/MFRE opcodes (direct
// malloc/aligned_alloc/free calls, routed here by codegen's
// is_extern_func_name special-casing) AND the cccc_ffi_* wrappers in
// stdlib.c that a bare malloc/free/calloc/realloc/aligned_alloc
// value resolves to when taken as a function pointer and
// called indirectly -- that indirect path bypasses codegen's
// syntactic routing entirely, so it needs these as plain callable functions
// rather than only as register-based opcode glue. cccc_vm_heap_calloc/
// realloc are built from cccc_vm_heap_malloc/free rather than
// extracted from their opcode counterparts (op_CALC_fn/op_REALC_fn), which
// remain untouched.
void *cccc_vm_heap_malloc(VirtualMachine *vm, long long requested_size);
// The same for a host value copied out for compile-time code.
void *cccc_vm_heap_malloc_comptime(VirtualMachine *vm, long long requested_size);
void *cccc_vm_heap_malloc_aligned(VirtualMachine *vm, long long requested_size,
                                  size_t alignment);
int cccc_vm_heap_free(VirtualMachine *vm, void *ptr);
void *cccc_vm_heap_calloc(VirtualMachine *vm, long long nmemb, long long size);
void *cccc_vm_heap_realloc(VirtualMachine *vm, void *ptr, long long new_size);

//
// vm.c
//

int vm_eval(VirtualMachine *vm);
int cccc_vm_eval_dispatch(VirtualMachine *vm, volatile Pc *current_pc);
#define CCCC_HOST_SIGNAL_RC (-4096)
int cccc_set_guest_signal_action(int sig, int action);
void cc_vm_profile_enable(VirtualMachine *vm);
// Start-of-run reset of the registered host data slots.
void cccc_reset_run_state(VirtualMachine *vm);

// Runs the function at `entry` as comptime code, nested in whatever the VM is
// doing (on top of a live session's frames, else on a fresh stack), and
// returns vm_eval's result. `setup` runs once the stack is positioned, to
// load arguments. `*ret` gets the value in REG_A0; the VM's own registers,
// stack and current function are restored afterwards. A compile error that
// unwinds out of the run (to vm->error_jmp_buf) is held back and reported in
// `*failed`: the caller restores its own state and then jumps there.
typedef void (*CcRunSetup)(VirtualMachine *vm, void *data);
int cc_run_comptime(VirtualMachine *vm, Pc entry, CcRunSetup setup,
                    void *setup_data, long long *ret, bool *failed);

typedef struct ExecState {
    long long  regs[32];
    FReg       fregs[32];
    Pc         pc;
    long long *bp;
    long long *sp;
    long long  cycle;
    long long *initial_sp;
    long long *initial_bp;
    long long *stack_seg;
    long long *stack_base;
    size_t     stack_committed;
    HeapMarks          heap_marks;
    FrameAllocs        frame_allocs;
    unsigned long long frame_epoch_counter;
    FrameEpochs        frame_epochs;
    SavedLinks         saved_links;
    HashMap            live_epochs;
    StackIntervals     stack_intervals;
    ComptimeFrames     comptime_frames;
    FrameRecords       frame_records;
    int                comptime_depth;
    jmp_buf           *error_jmp_buf;
    unsigned int       sig_blocked;
    int                sig_depth;
    SigFrames         *sig_frames;
} ExecState;

void cccc_exec_state_save(VirtualMachine *vm, ExecState *state);
void cccc_exec_state_restore(VirtualMachine *vm, const ExecState *state);
int cccc_exec_state_alloc_stack(VirtualMachine *vm, ExecState *state);
void cccc_exec_state_release_stack(VirtualMachine *vm, ExecState *state);
// Reclaims the heap marks of a worker whose frames were abandoned without
// LEV3 (pthread_exit, thrd_exit).
void cccc_heap_marks_unwind_thread(VirtualMachine *vm);
void cccc_exec_state_prepare_call(VirtualMachine *vm, ExecState *state,
                                  Pc entry, long long arg);

typedef struct Gil Gil;

// The running thread's share of the VM, kept while it waits without the GIL.
typedef struct {
    ExecState     exec;
    ThreadRecord *active_thread;
    char         *tls_seg;
    size_t        tls_size;
    // Kept here because the VM may be torn down while the thread waits.
    Gil          *gil;
    unsigned      gil_takes; // what cccc_gil_release_held returned
} GilPause;

// A call into a host library made without the GIL, so library threads can
// call back into the program while it runs (threads.c).
typedef struct CcHostCall {
    VirtualMachine    *vm;
    GilPause           pause;
    struct CcHostCall *outer;
} CcHostCall;
void cccc_host_call_begin(VirtualMachine *vm, CcHostCall *call);
void cccc_host_call_end(VirtualMachine *vm, CcHostCall *call);
// This thread's host call into `vm` in progress without the GIL, or NULL.
CcHostCall *cccc_host_call_current(VirtualMachine *vm);
// A cc_call that a host function on this thread made while guest code waits
// below it: exit ends only this call, whatever the other threads do.
typedef struct CcNestedCall {
    VirtualMachine      *vm;
    struct CcNestedCall *outer;
    bool                 exited;
    bool                 interrupted;
    int                  status;
} CcNestedCall;
CcNestedCall *cccc_nested_call_current(const VirtualMachine *vm);

// interrupt.c. A cc_call or cc_run is between begin, which returns what end
// takes, and end. A guest thread only names its VM.
VirtualMachine *cccc_interruptible_begin(VirtualMachine *vm);
void cccc_interruptible_end(VirtualMachine *vm, VirtualMachine *outer);
void cccc_interrupt_thread_begin(VirtualMachine *vm);
typedef enum {
    CC_INTERRUPT_NONE,
    CC_INTERRUPT_WAITING, // keep polling
    CC_INTERRUPT_ENDS,    // the thread is set to unwind
} CcInterruptPoll;
CcInterruptPoll cccc_interrupt_poll(VirtualMachine *vm);
// Takes the GIL for a call from the host, also from a guest thread that spins.
void cccc_gil_acquire_for_host(VirtualMachine *vm);
// Hands the GIL over if a thread waits for it. For a guest thread that sees an
// interrupt or a waiting host.
void cccc_thrd_let_main_in(VirtualMachine *vm);
// Takes the GIL for a host that uses the API, also from a function that guest
// code called.
typedef struct {
    CcHostCall *call;
    bool        main;
} CcHostEntry;
CcHostEntry cccc_host_enter(VirtualMachine *vm);
// The running call's faults, kept apart from those of comptime code that a
// compile inside it runs.
typedef struct {
    bool        fault;
    const char *op;
    Pc          pc;
    int         signal;
} CcOuterFault;
CcOuterFault cccc_outer_fault_save(VirtualMachine *vm);
void         cccc_outer_fault_restore(VirtualMachine *vm, CcOuterFault f);
void cccc_host_leave(VirtualMachine *vm, CcHostEntry entry);
// Runs guest function `fn_value` on a host thread with no guest frame (a
// library's own thread), giving the thread a stack and thread-local storage
// of its own on first use. A fault there goes to cccc_thread_fault_report.
void cccc_thrd_call_adopted(VirtualMachine *vm, long long fn_value,
                              const CcArgs *a, long long *out_ival,
                              double *out_fval);
// Marks the adopted threads blocked inside a callback: they never run in the
// VM again. Call with the GIL held.
void cccc_thrd_orphan_adopted(VirtualMachine *vm);
// At teardown's request (vm->teardown_stop), a thread running guest code
// lets the GIL go and never runs in the VM again. Returns on main.
void cccc_thrd_stop_for_teardown(VirtualMachine *vm);
// Detaches `vm`'s adopted threads, freeing the stacks of all but the orphaned.
void cccc_thrd_release_adopted(VirtualMachine *vm);
void cccc_gil_init(VirtualMachine *vm);
void cccc_gil_destroy(VirtualMachine *vm);
void cccc_gil_abandon(VirtualMachine *vm);
void cccc_gil_acquire(VirtualMachine *vm);
void cccc_gil_release(VirtualMachine *vm);
// For a caller inside cccc_unwind_hold_begin/end.
unsigned cccc_gil_take_held(VirtualMachine *vm, Gil *gil);
unsigned cccc_gil_release_held(VirtualMachine *vm);
void cccc_gil_release_to(VirtualMachine *vm, int depth);
bool cccc_gil_held(const VirtualMachine *vm);
// After a release that returned `takes`: returns once no
// thread waits for it, or one has taken it.
void cccc_gil_let_waiter_in(Gil *gil, unsigned takes);
bool cccc_gil_wanted(const VirtualMachine *vm); // a thread waits for it
bool cccc_gil_try_acquire(VirtualMachine *vm);
// Brackets host-side work on a VM whose guest threads outlive it (a REPL
// session): no thread runs inside, and main gets its execution state back.
// Enter returns false, and leave then does nothing, when the caller already
// holds the GIL.
bool cccc_main_enter(VirtualMachine *vm);
void cccc_main_leave(VirtualMachine *vm, bool entered);
// begin returns this thread's hold, which end_on takes back without a
// second thread-local lookup.
typedef struct CcUnwindHold CcUnwindHold;
CcUnwindHold *cccc_unwind_hold_begin(void);
void          cccc_unwind_hold_end(void);
void          cccc_unwind_hold_end_on(CcUnwindHold *hold);

// A signal handler asks its thread to leave guest code through `jump`. It runs
// at the thread's next VM dispatch poll, where no host code is mid-way
// through, or when the hold ends. Returns:
enum {
    CCCC_UNWIND_QUEUED,  // `jump` runs at the next poll
    CCCC_UNWIND_HELD,    // inside a hold: `jump` runs when it ends
    CCCC_UNWIND_OVERDUE, // an earlier request was never taken, so the thread
                         // is stuck in host code and the caller must jump
};
int cccc_unwind_request(void (*jump)(void));
// Drops the thread's request, if any.
void cccc_unwind_cancel(void);
// The dispatch poll: the pending jump if it may run now.
void (*cccc_unwind_take(void))(void);
extern volatile sig_atomic_t _cccc_unwind_pending;

// State a longjmp out of cc_run_at (a failed Assert or a timeout) can leave
// stale, snapshotted before each harness setjmp and restored where it lands.
// Host resources a callback held (qsort scratch) are not recoverable.
//
// A callback wrapper that parks per-call state in a thread-local slot (qsort's
// comparator) pushes the slot's old value here and pops it
// after the host call. A guest longjmp out of the callback skips the pop, so
// the unwind restores every entry newer than the landing pad.
typedef struct CcSlotSave CcSlotSave;
struct CcSlotSave {
    CcSlotSave   *previous;
    void         *slot;
    size_t        size;
    unsigned char saved[sizeof(long long)];
};

extern _Thread_local CcSlotSave *cccc_slot_saves;

static inline void cccc_slot_save_push(CcSlotSave *e, void *slot, size_t size) {
    e->slot     = slot;
    e->size     = size;
    e->previous = cccc_slot_saves;
    memcpy(e->saved, slot, size);
    cccc_slot_saves = e;
}

static inline void cccc_slot_save_pop(CcSlotSave *e) {
    memcpy(e->slot, e->saved, e->size);
    cccc_slot_saves = e->previous;
}

// A wrapper's slots: the guest function value and the fault latch.
typedef struct {
    CcSlotSave value, faulted;
} CcCallbackSlots;

static inline void cccc_callback_slots_enter(CcCallbackSlots *s,
                                             long long *value_slot,
                                             long long value, int *faulted_slot) {
    cccc_slot_save_push(&s->value, value_slot, sizeof *value_slot);
    cccc_slot_save_push(&s->faulted, faulted_slot, sizeof *faulted_slot);
    *value_slot   = value;
    *faulted_slot = 0;
}

// Restores both slots; returns whether a callback faulted.
static inline int cccc_callback_slots_leave(CcCallbackSlots *s) {
    int faulted = *(int *)s->faulted.slot;
    cccc_slot_save_pop(&s->faulted);
    cccc_slot_save_pop(&s->value);
    return faulted;
}

typedef struct {
    int         gil_depth;
    uint32_t    flags;
    int         debugger_attached;
    void       *callback_frame;
    void       *eval_landing;
    CcSlotSave *slot_saves;
    void       *run_guard;
} CcUnwindPoint;

void cccc_unwind_point_save(VirtualMachine *vm, CcUnwindPoint *p);
void cccc_unwind_point_restore(VirtualMachine *vm, const CcUnwindPoint *p);
// As above, for a caller that goes on running the program.
void cccc_unwind_point_resume(VirtualMachine *vm, const CcUnwindPoint *p);
// Only the flags and debugger fields the unwind point holds.
void cccc_unwind_point_restore_state(VirtualMachine       *vm,
                                     const CcUnwindPoint *p);

// A guest longjmp whose target is outside the innermost guest callback
// (cccc_call_guest_callback_ex) leaves the callback and every native frame
// between it and the vm_eval that made the native call: the host frames are
// abandoned with a C longjmp to that vm_eval's landing pad. Returns only when
// the target stays inside the callback, or there is none.
void cccc_callback_longjmp_leave(VirtualMachine *vm, long long *target_bp);
// False when the longjmp would leave a callback that no vm_eval encloses, or
// one that the host made with cc_call.
bool cccc_callback_longjmp_allowed(const long long *target_bp);
// Drops the callback/landing/slot chains after a compile error longjmps out of
// running guest code, so no later longjmp reads the abandoned frames.
void cccc_callback_chains_abandon(void);

void cccc_slot_saves_unwind_to(CcSlotSave *head);

// vm.c — global pointer to the currently executing VM (set/cleared by
// cc_run_at)
extern VirtualMachine *cc_running_vm;

void register_ctype_functions(VirtualMachine *vm);
void register_fenv_functions(VirtualMachine *vm);
void register_locale_functions(VirtualMachine *vm);
// exit() after the guest's atexit handlers and destructors have run.
void cccc_guest_exit(int status);
// A thread other than main's faulted. Records it, and ends the process if
// vm->fault_ends_process. Call with the GIL held and the thread's stack usable.
// On a thread the host made, the host's own exit handlers are skipped: one may
// be waiting for this thread.
void cccc_thread_fault_report(VirtualMachine *vm, bool host_thread);
void register_math_functions(VirtualMachine *vm);
void register_fpclass_functions(VirtualMachine *vm);
bool cc_is_fpclass_function(const char *name);
void register_complex_functions(VirtualMachine *vm);
void register_errno_functions(VirtualMachine *vm);
void register_threads_functions(VirtualMachine *vm);
void cccc_thrd_cleanup(VirtualMachine *vm);
bool cccc_thrd_should_abandon(VirtualMachine *vm);
// Whether the caller is the thread that runs the VM for its host.
bool cccc_thrd_is_main(void);
// The host function `name` is about to be called. True if the thread was
// cancelled and ends here instead. A sleep is swapped for one that wakes when
// the thread is cancelled; end it with cccc_thrd_cancel_after_sleep.
bool cccc_thrd_cancel_point(VirtualMachine *vm, const char *name, void **func_ptr);
bool cccc_thrd_cancel_after_sleep(VirtualMachine *vm);
void cccc_thrd_main_unwinding(VirtualMachine *vm);
void cccc_thrd_main_park(VirtualMachine *vm);
void cccc_thrd_main_reclaim(VirtualMachine *vm);
bool cccc_thrd_any_live(VirtualMachine *vm);
// Ends the threads a comptime run at `level` started (at that depth or
// deeper), as returning from main ends a program's: each quits when it next
// takes the GIL, without touching the VM. Call with the GIL held.
void cccc_thrd_end_comptime(VirtualMachine *vm, int level);
int  cccc_thrd_reap_abandoned(VirtualMachine *vm, unsigned epoch,
                                 int grace_ms, int *stopped);
void register_signal_functions(VirtualMachine *vm);

/* VM-managed signal pending flags (set only by async-safe native shims) */
extern volatile sig_atomic_t _cccc_pending[CCCC_NSIG];
extern volatile sig_atomic_t _cccc_any_pending;

/* Async-safe native shim installed for user-registered VM signal handlers */
void _cccc_sig_shim(int sig);
/* Whether another handler fits: the thread has a free SigFrame (made on first
   use). Call before pushing the handler's return address. */
bool cccc_signal_can_nest(VirtualMachine *vm);
/* Pushes the frame that blocks the signal until its handler returns; call
   after the return address is pushed. `async`: delivered between instructions,
   so the registers are snapshotted. */
void cccc_signal_enter_handler(VirtualMachine *vm, int sig, bool async);
/* Called from the dispatch loop while sig_depth != 0: ends the frames of
   handlers that have returned. */
void cccc_signal_poll_handler_returns(VirtualMachine *vm);
void cccc_signal_frames_free(VirtualMachine *vm, SigFrames *frames);
void cccc_signal_frames_free_all(VirtualMachine *vm);
void register_stdio_functions(VirtualMachine *vm);
void register_stdlib_functions(VirtualMachine *vm);
void register_string_functions(VirtualMachine *vm);

void register_time_functions(VirtualMachine *vm);
void register_wide_functions(VirtualMachine *vm);
void register_wide_bitint_functions(VirtualMachine *vm);
