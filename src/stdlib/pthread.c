// GIL-backed C11 threads for CCCC VM code, on host pthreads.
#include "../cccc.h"
#include "../internal.h"

#if !defined(_WIN32) && !defined(_WIN64)
#include <errno.h>
#include <pthread.h>
#include <string.h>

// Mirrors TSS_DTOR_ITERATIONS in include/threads.h (the guest-visible C11
// macro) -- this is the host-side implementation file, compiled independently
// of the guest stdlib headers, so the value is duplicated rather than shared.
#define CCCC_TSS_DTOR_ITERATIONS 4

typedef struct CCCCUserMutex {
    void *handle;
    long  state;
    int   type; // 0 (default/normal) or PTHREAD_MUTEX_RECURSIVE/etc, set via
                // pthread_mutexattr_settype() before the first lock/init.
} CCCCUserMutex;

typedef struct CCCCUserCond {
    void *handle;
    long  state;
} CCCCUserCond;

typedef struct CCCCPthreadValue {
    int                      key;
    void                    *value;
    struct CCCCPthreadValue *next;
} CCCCPthreadValue;

struct PthreadKeyRecord {
    int key;
    // Guest byte offset (or FFI token) for the registered destructor -- NOT a
    // host-callable pointer. Must be invoked via cccc_call_guest_callback,
    // never called directly (see run_tss_destructors below).
    long long                destructor_value;
    int                      deleted;
    struct PthreadKeyRecord *next;
};

struct ThreadRecord {
    pthread_t            host_thread;
    VirtualMachine      *vm;
    ExecState            exec;
    long long            start_fn;
    void                *arg;
    void                *retval;
    int                  vm_rc;
    int                  exited;
    int                  detached;
    int                  joined;
    CCCCPthreadValue    *values;
    struct ThreadRecord *next;
    // Lock-order tracking (CCCC_THREAD_SAFETY)
    void **held_locks; // array of CCCCUserMutex* currently held
    int    held_locks_count;
    int    held_locks_cap;
    // Per-thread TLS segment (copy of vm->tls_template made at thread creation,
    // or of vm->ct_tls_template when comptime code made the thread)
    char  *tls_seg;
    size_t tls_size;
    // The creator's comptime depth (0 for a program thread).
    int    comptime_level;
    // Its comptime run has returned: quit at the next GIL acquire.
    bool   comptime_ended;
    // The VM was torn down while it ran: it exits before touching the VM again.
    int    orphaned;
    // Set when THIS thread called pthread_exit()/thrd_exit() itself (as
    // opposed to just returning from its start function). Only meaningful
    // for the main thread's record today: cc_run (vm.c) checks it after
    // cc_run_at(main) returns to decide whether to drain TSS/pthread-key
    // destructors for main, since POSIX/glibc run them for an explicit
    // pthread_exit() but not for a plain `return` from main() (#863).
    int exited_via_pthread_exit;
    // Test that created this thread (vm->thread_epoch, 0 outside a test), and
    // whether that test was abandoned. Both only touched under the GIL.
    unsigned             epoch;
    int                  abandoned;
    struct ThreadRecord *test_next; // vm->test_threads, while epoch != 0
    // A host library thread's record: vm->adopted_threads and the host
    // thread's own list, both under adopted_lock.
    struct ThreadRecord *adopted_next;
    struct ThreadRecord *host_next;
    bool                 adopted;
    bool                 in_callback; // under the GIL
};

struct PthreadState {
    ThreadRecord main_thread;
};

// Main's execution state as of its last GIL release during a test. A failed
// or timed-out test unwinds main without it resuming, leaving the VM holding
// another thread's state; the harness puts this back.
typedef struct {
    ExecState     exec;
    ThreadRecord *active;
    int           released;
} MainSnapshot;

static VirtualMachine *current_vm(void) {
    return cccc_current_ffi_vm();
}

// `self` is the guest thread running on this host thread (NULL on main and
// elsewhere); `host_call` the innermost GIL-less host call. Together, so the
// hand-off around a host call reads them with one thread-local lookup.
typedef struct {
    ThreadRecord *self;
    CcHostCall   *host_call;
} ThreadLocals;
static _Thread_local ThreadLocals t_locals;
// Where a comptime thread whose run has ended leaves its frames (in
// vm_thread_start, holding the GIL).
static _Thread_local jmp_buf *t_ended_jmp;

// Whether the calling guest thread belongs to a test the harness has given up
// on. Call with the GIL held. The result is sticky: a thread that wakes in a
// later test still reports true.
static bool should_abandon(VirtualMachine *vm, ThreadRecord *rec) {
    if (!rec || rec->vm != vm)
        return false;
    if (!rec->abandoned) {
        unsigned epoch = __atomic_load_n(&vm->abandon_epoch, __ATOMIC_SEQ_CST);
        if (!epoch || rec->epoch != epoch)
            return false;
        rec->abandoned = 1;
    }
    return true;
}

bool cccc_pthread_should_abandon(VirtualMachine *vm) {
    return should_abandon(vm, t_locals.self);
}

static PthreadState *pthread_state(VirtualMachine *vm) {
    if (!vm->pthread_state) {
        vm->pthread_state = calloc(1, sizeof(PthreadState));
        if (!vm->pthread_state)
            return NULL;
        vm->pthread_state->main_thread.vm          = vm;
        vm->pthread_state->main_thread.host_thread = pthread_self();
    }
    return vm->pthread_state;
}

static ThreadRecord *current_thread(VirtualMachine *vm) {
    PthreadState *state = pthread_state(vm);
    if (!state)
        return NULL;
    return vm->active_thread ? vm->active_thread : &state->main_thread;
}

// A GilPause (internal.h) restores vm->active_thread and current_tls_seg with
// the exec state: another thread changes them while this one waits.

// Main thread only, and only under --testing (vm->thread_epoch != 0).
static void main_released(VirtualMachine *vm, const ThreadRecord *self,
                          const ExecState *exec) {
    if (self || !vm->thread_epoch)
        return;
    MainSnapshot *snap = vm->main_snapshot;
    if (!snap && !(snap = vm->main_snapshot = calloc(1, sizeof(*snap))))
        return;
    snap->exec     = *exec;
    snap->active   = vm->active_thread;
    snap->released = 1;
}

// Main still holds the GIL: keep its state before other threads can overwrite
// the VM's.
void cccc_pthread_main_park(VirtualMachine *vm) {
    if (t_locals.self)
        return;
    MainSnapshot *snap = vm->main_snapshot;
    if (!snap && !(snap = vm->main_snapshot = calloc(1, sizeof(*snap))))
        return;
    cccc_exec_state_save(vm, &snap->exec);
    snap->active   = vm->active_thread;
    snap->released = 1;
}

// Main is unwinding out of a test.
void cccc_pthread_main_unwinding(VirtualMachine *vm) {
    if (vm->thread_epoch && vm->test_threads)
        cccc_pthread_main_park(vm);
}

// Start of a top-level run on main: a worker that ran since main last held
// the GIL left its own stack, TLS and epochs in the VM's fields.
void cccc_pthread_main_reclaim(VirtualMachine *vm) {
    MainSnapshot *snap = vm->main_snapshot;
    if (t_locals.self || !snap || !snap->released)
        return;
    cccc_exec_state_restore(vm, &snap->exec);
    vm->active_thread   = snap->active;
    // Not snapshotted: a reload can give main its first thread-local while the
    // snapshot is parked.
    vm->current_tls_seg  = vm->main_tls_seg;
    vm->current_tls_size = vm->tls_live_size;
    snap->released      = 0;
}

static void main_resumed(VirtualMachine *vm, const ThreadRecord *self) {
    MainSnapshot *snap = vm->main_snapshot;
    if (!self && snap)
        snap->released = 0;
}

// The hand-off reads each thread-local once: on macOS every read is a call.
static void release_gil_as(VirtualMachine *vm, GilPause *pause,
                           const ThreadRecord *self) {
    CcUnwindHold *hold = cccc_unwind_hold_begin();
    pause->active_thread = vm->active_thread;
    pause->tls_seg       = vm->current_tls_seg;
    pause->tls_size      = vm->current_tls_size;
    pause->gil_takes     = vm->gil_takes;
    cccc_exec_state_save(vm, &pause->exec);
    main_released(vm, self, &pause->exec);
    cccc_gil_release_held(vm);
    cccc_unwind_hold_end_on(hold);
}

static void save_and_release_gil(VirtualMachine *vm, GilPause *pause) {
    release_gil_as(vm, pause, t_locals.self);
}

// A host library's thread is not ours to end: it waits, and the process exits
// around it.
static void exit_if_orphaned_rec(const ThreadRecord *self) {
    if (!self || !__atomic_load_n(&self->orphaned, __ATOMIC_ACQUIRE))
        return;
    if (self->adopted)
        for (;;)
            pause();
    pthread_exit(NULL);
}

static void exit_if_orphaned(void) {
    exit_if_orphaned_rec(t_locals.self);
}

static void acquire_gil_as(VirtualMachine *vm, const GilPause *pause,
                           ThreadRecord *self) {
    exit_if_orphaned_rec(self);
    CcUnwindHold *hold = cccc_unwind_hold_begin();
    cccc_gil_acquire_held(vm);
    // The VM's state is someone else's now: leave before restoring this one,
    // handing the record what it owns so cleanup frees it.
    if (self && self->comptime_ended) {
        self->exec = pause->exec;
        longjmp(*t_ended_jmp, 1);
    }
    // Unless no other thread has had the GIL since, which leaves the VM as
    // this thread left it.
    if (vm->gil_takes != pause->gil_takes + 1) {
        vm->active_thread    = pause->active_thread;
        vm->current_tls_seg  = pause->tls_seg;
        vm->current_tls_size = pause->tls_size;
        cccc_exec_state_restore(vm, &pause->exec);
    }
    main_resumed(vm, self);
    // The dispatch loop's safe point ends the thread on its next instruction.
    if (should_abandon(vm, self))
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
    cccc_unwind_hold_end_on(hold);
}

static void acquire_and_restore_gil(VirtualMachine *vm, const GilPause *pause) {
    acquire_gil_as(vm, pause, t_locals.self);
}

void cccc_host_call_begin(VirtualMachine *vm, CcHostCall *call) {
    ThreadLocals *locals = &t_locals;
    call->vm             = vm;
    call->outer          = locals->host_call;
    locals->host_call    = call;
    release_gil_as(vm, &call->pause, locals->self);
}

void cccc_host_call_end(VirtualMachine *vm, CcHostCall *call) {
    ThreadLocals *locals = &t_locals;
    acquire_gil_as(vm, &call->pause, locals->self);
    locals->host_call = call->outer;
}

CcHostCall *cccc_host_call_current(VirtualMachine *vm) {
    CcHostCall *call = t_locals.host_call;
    return call && call->vm == vm ? call : NULL;
}

static void link_thread(VirtualMachine *vm, ThreadRecord *rec) {
    rec->next          = vm->thread_records;
    vm->thread_records = rec;
}

static void unlink_thread(VirtualMachine *vm, ThreadRecord *rec) {
    ThreadRecord **cur = &vm->thread_records;
    while (*cur) {
        if (*cur == rec) {
            *cur      = rec->next;
            rec->next = NULL;
            return;
        }
        cur = &(*cur)->next;
    }
}

bool cccc_pthread_any_live(VirtualMachine *vm) {
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if (!rec->exited)
            return true;
    return false;
}

void cccc_pthread_end_comptime(VirtualMachine *vm, int level) {
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if (!rec->exited && rec->comptime_level >= level)
            rec->comptime_ended = true;
}

// The record stays linked, so a handle comptime code kept is still valid: a
// later join of it fails with EINVAL.
static void *end_comptime_thread(VirtualMachine *vm, ThreadRecord *rec) {
    cccc_host_signal_unwind_thread();
    cccc_callback_chains_abandon();
    rec->exited = 1;
    if (!rec->detached) {
        pthread_detach(rec->host_thread);
        rec->detached = 1;
    }
    cccc_gil_release(vm);
    return NULL;
}

// An error or fault in a comptime thread fails the run that started it.
static void comptime_thread_failed(VirtualMachine *vm, ThreadRecord *rec) {
    int failed = vm->comptime_failed_level;
    if (!failed || rec->comptime_level < failed)
        vm->comptime_failed_level = rec->comptime_level;
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
}

static void free_thread_record(ThreadRecord *rec) {
    if (!rec)
        return;
    if (rec->epoch && rec->vm) {
        ThreadRecord **cur = &rec->vm->test_threads;
        while (*cur && *cur != rec)
            cur = &(*cur)->test_next;
        if (*cur)
            *cur = rec->test_next;
    }
    CCCCPthreadValue *value = rec->values;
    while (value) {
        CCCCPthreadValue *next = value->next;
        free(value);
        value = next;
    }
    free(rec->held_locks);
    free(rec->tls_seg);
    rec->tls_seg = NULL;
    cccc_exec_state_release_stack(rec->vm, &rec->exec);
    free(rec);
}

// ---------------------------------------------------------------------------
// Thread-safety helpers (CCCC_THREAD_SAFETY)
// ---------------------------------------------------------------------------

int cccc_thread_held_lock_count(VirtualMachine *vm) {
    if (!vm || !vm->pthread_state)
        return 0;
    ThreadRecord *tr =
        vm->active_thread ? vm->active_thread : &vm->pthread_state->main_thread;
    return tr->held_locks_count;
}

static void thread_add_held_lock(ThreadRecord *tr, void *mutex) {
    if (tr->held_locks_count >= tr->held_locks_cap) {
        int    new_cap = tr->held_locks_cap ? tr->held_locks_cap * 2 : 4;
        void **new_arr =
            realloc(tr->held_locks, (size_t)new_cap * sizeof(void *));
        if (!new_arr)
            return;
        tr->held_locks     = new_arr;
        tr->held_locks_cap = new_cap;
    }
    tr->held_locks[tr->held_locks_count++] = mutex;
}

static void thread_remove_held_lock(ThreadRecord *tr, void *mutex) {
    for (int i = 0; i < tr->held_locks_count; i++) {
        if (tr->held_locks[i] == mutex) {
            tr->held_locks[i] = tr->held_locks[--tr->held_locks_count];
            return;
        }
    }
}

// Returns 1 if the edge (from -> to) exists in the lock graph.
static int lock_graph_has_edge(VirtualMachine *vm, void *from, void *to) {
    for (int i = 0; i < vm->lock_graph_size; i++) {
        if (vm->lock_graph_from[i] == from && vm->lock_graph_to[i] == to)
            return 1;
    }
    return 0;
}

static void lock_graph_add_edge(VirtualMachine *vm, void *from, void *to) {
    if (lock_graph_has_edge(vm, from, to))
        return;
    if (vm->lock_graph_size >= vm->lock_graph_cap) {
        int    new_cap = vm->lock_graph_cap ? vm->lock_graph_cap * 2 : 8;
        void **new_from =
            realloc(vm->lock_graph_from, (size_t)new_cap * sizeof(void *));
        void **new_to =
            realloc(vm->lock_graph_to, (size_t)new_cap * sizeof(void *));
        if (!new_from || !new_to) {
            free(new_from);
            free(new_to);
            return;
        }
        vm->lock_graph_from = new_from;
        vm->lock_graph_to   = new_to;
        vm->lock_graph_cap  = new_cap;
    }
    vm->lock_graph_from[vm->lock_graph_size] = from;
    vm->lock_graph_to[vm->lock_graph_size]   = to;
    vm->lock_graph_size++;
}

// Returns 1 if the lock attempt should be aborted (double-lock), 0 otherwise.
static int check_lock_safety(VirtualMachine *vm, ThreadRecord *tr,
                             void *mutex) {
    // Double-lock check: print diagnostic and return 1 so the caller returns
    // EDEADLK immediately instead of blocking forever on a non-recursive mutex.
    for (int i = 0; i < tr->held_locks_count; i++) {
        if (tr->held_locks[i] == mutex) {
            fprintf(stderr,
                    "\n====== DEADLOCK: double-lock detected ======\n"
                    "Thread %p attempted to lock mutex %p a second time\n"
                    "without an intervening unlock (non-recursive mutex).\n"
                    "============================================\n",
                    (void *)tr, mutex);
            return 1;
        }
    }
    // Lock-order inversion check: for each lock H currently held, see if the
    // reverse edge (mutex -> H) already exists in the graph.
    for (int i = 0; i < tr->held_locks_count; i++) {
        void *held = tr->held_locks[i];
        if (lock_graph_has_edge(vm, mutex, held)) {
            fprintf(stderr,
                    "\n====== LOCK ORDER INVERSION detected ======\n"
                    "Thread %p is acquiring mutex %p while holding %p,\n"
                    "but another thread previously acquired them in the "
                    "opposite order.\nThis is a potential deadlock.\n"
                    "===========================================\n",
                    (void *)tr, mutex, held);
        }
        lock_graph_add_edge(vm, held, mutex);
    }
    return 0;
}

// Forward declaration -- defined below alongside the rest of the TSS/key
// machinery (find_key, wrap_pthread_key_create, etc). Invokes every
// tss_create/pthread_key_create destructor still owed to `rec` per C11
// 7.26.6.1p2, run from vm_thread_start below while the worker's VM context
// (active_thread, current_tls_seg, sp/bp) is still live.
static void run_tss_destructors(VirtualMachine *vm, ThreadRecord *rec);

static void *vm_thread_start(void *arg) {
    ThreadRecord   *rec = arg;
    VirtualMachine *vm  = rec->vm;

    t_locals.self = rec;
    jmp_buf ended;
    t_ended_jmp = &ended;
    if (setjmp(ended) != 0)
        return end_comptime_thread(vm, rec);
    exit_if_orphaned();
    cccc_gil_acquire(vm);
    if (rec->comptime_ended)
        return end_comptime_thread(vm, rec);
    ThreadRecord *saved_active  = vm->active_thread;
    char         *saved_tls_seg  = vm->current_tls_seg;
    size_t        saved_tls_size = vm->current_tls_size;
    vm->active_thread            = rec;
    // Point current_tls_seg at this thread's private TLS copy
    if (rec->tls_seg) {
        vm->current_tls_seg  = rec->tls_seg;
        vm->current_tls_size = rec->tls_size;
    }
    cccc_exec_state_restore(vm, &rec->exec);
    // Created but not yet scheduled when its test was abandoned: end without
    // running guest code.
    if (cccc_pthread_should_abandon(vm)) {
        cccc_thread_exit_begin();
        vm->regs[REG_A0] = 0;
        vm->pc           = CCCC_INVALID_PC;
    }
    // vm_eval's value is the start function's own return (REG_A0) on a clean
    // return; only reaching the sentinel pc says the thread did not trap.
    // A compile error in a comptime thread unwinds to its own handler.
    CcUnwindPoint unwind;
    cccc_unwind_point_save(vm, &unwind);
    jmp_buf       error_jb;
    volatile int  rc      = 0;
    volatile bool errored = false;
    if (!rec->comptime_level) {
        rc = vm_eval(vm);
    } else if (setjmp(error_jb) == 0) {
        vm->error_jmp_buf = &error_jb;
        rc                = vm_eval(vm);
    } else {
        cccc_unwind_point_restore_state(vm, &unwind);
        cccc_gil_release_to(vm, unwind.gil_depth);
        errored = true;
    }
    vm->error_jmp_buf = NULL;
    // Before the TSS destructors, which call back into the guest.
    cccc_thread_exit_end();
    cccc_heap_marks_unwind_thread(vm);
    rec->vm_rc  = errored                    ? -1
                  : vm->pc == CCCC_INVALID_PC ? 0
                                              : (rc ? rc : -1);
    if (rec->vm_rc && rec->comptime_level)
        comptime_thread_failed(vm, rec);
    // pthread_exit recorded its value; REG_A0 may be a restored callback
    // frame's.
    if (!rec->exited_via_pthread_exit)
        rec->retval = (void *)vm->regs[REG_A0];
    rec->exited = 1;
    // Run TSS destructors here, before anything below unwinds this thread's
    // VM context -- this is the only point where active_thread == rec,
    // current_tls_seg == rec->tls_seg, and sp/bp are still the worker's, all
    // of which cccc_call_guest_callback requires (see its contract in
    // internal.h). A plain `return` from main() intentionally does NOT reach
    // here (matches glibc); pthread_exit() called ON the main thread also
    // doesn't run key destructors in cccc today -- that's a separate,
    // post-GIL-release teardown path, tracked as a followup ticket.
    if (!rec->abandoned)
        run_tss_destructors(vm, rec);
    cccc_exec_state_save(vm, &rec->exec);
    vm->active_thread    = saved_active;
    vm->current_tls_seg  = saved_tls_seg;
    vm->current_tls_size = saved_tls_size;

    if (rec->detached) {
        unlink_thread(vm, rec);
        cccc_gil_release(vm);
        free_thread_record(rec);
        return NULL;
    }

    cccc_gil_release(vm);
    return rec->retval;
}

// Host library threads that called back into the program. A record is made
// on the thread's first callback into a VM and kept until the thread exits
// or the VM is destroyed, whichever comes first.
static pthread_mutex_t             adopted_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t               adopted_key;
static pthread_once_t              adopted_once = PTHREAD_ONCE_INIT;
static _Thread_local ThreadRecord *t_adopted;

// A callback's frames are gone by the time it returns, so nothing here needs
// the VM's heap or the GIL. Call under adopted_lock.
static void release_adopted_storage(ThreadRecord *rec) {
    CCCCPthreadValue *value = rec->values;
    while (value) {
        CCCCPthreadValue *next = value->next;
        free(value);
        value = next;
    }
    rec->values = NULL;
    free(rec->held_locks);
    rec->held_locks = NULL;
    free(rec->tls_seg);
    rec->tls_seg = NULL;
    cccc_exec_state_release_stack(rec->vm, &rec->exec);
    rec->vm = NULL;
}

// The VM's state stays its owner's: a thread taking the GIL without
// restoring its own (teardown, a run after main) still finds it.
typedef struct {
    GilPause        owner;
    ThreadRecord   *self;
    VirtualMachine *ffi_vm;
} AdoptedRun;

// Call with the GIL held.
static void adopted_enter(VirtualMachine *vm, ThreadRecord *rec,
                          AdoptedRun *run) {
    run->owner.active_thread = vm->active_thread;
    run->owner.tls_seg       = vm->current_tls_seg;
    run->owner.tls_size      = vm->current_tls_size;
    cccc_exec_state_save(vm, &run->owner.exec);
    run->self         = t_locals.self;
    run->ffi_vm       = cccc_current_ffi_vm();
    t_locals.self        = rec;
    rec->in_callback  = true;
    vm->active_thread = rec;
    if (rec->tls_seg) {
        vm->current_tls_seg  = rec->tls_seg;
        vm->current_tls_size = rec->tls_size;
    }
    cccc_exec_state_prepare_call(vm, &rec->exec, 0, 0);
    cccc_exec_state_restore(vm, &rec->exec);
    cccc_ffi_vm_set(vm);
}

static void adopted_leave(VirtualMachine *vm, ThreadRecord *rec,
                          const AdoptedRun *run) {
    cccc_ffi_vm_set(run->ffi_vm);
    cccc_exec_state_save(vm, &rec->exec);
    cccc_exec_state_restore(vm, &run->owner.exec);
    vm->active_thread    = run->owner.active_thread;
    vm->current_tls_seg  = run->owner.tls_seg;
    vm->current_tls_size = run->owner.tls_size;
    t_locals.self           = run->self;
    rec->in_callback     = false;
}

static void run_exit_tss_destructors(VirtualMachine *vm, ThreadRecord *rec);

static bool has_tss_values(const ThreadRecord *rec) {
    for (const CCCCPthreadValue *value = rec->values; value; value = value->next)
        if (value->value)
            return true;
    return false;
}

// A GIL holder may be waiting for this thread to end: a library's atexit
// handler joining it after the program called exit(), or a compile-time
// host call. The destructors are skipped then.
static bool take_gil_at_exit(VirtualMachine *vm, CallbackGate *gate) {
    for (;;) {
        if (cccc_gil_try_acquire(vm)) {
            if (!__atomic_load_n(&vm->comptime_depth, __ATOMIC_RELAXED))
                return true;
            cccc_gil_release(vm);
            return false;
        }
        if (__atomic_load_n(&vm->exit_started, __ATOMIC_ACQUIRE) ||
            __atomic_load_n(&vm->comptime_depth, __ATOMIC_RELAXED) ||
            cc_ffi_gate_closed(gate))
            return false;
        usleep(1000);
    }
}

// Runs the thread's tss_create destructors in each VM still alive, then
// frees its records. Never takes the GIL under adopted_lock (lock order:
// GIL, then adopted_lock).
static void adopted_thread_exit(void *head) {
    for (ThreadRecord *rec = head; rec; rec = rec->host_next) {
        pthread_mutex_lock(&adopted_lock);
        VirtualMachine *vm   = rec->vm;
        CallbackGate   *gate = NULL;
        if (vm && has_tss_values(rec))
            gate = cc_ffi_gate_enter(vm);
        pthread_mutex_unlock(&adopted_lock);
        if (!gate)
            continue;
        if (take_gil_at_exit(vm, gate)) {
            run_exit_tss_destructors(vm, rec);
            cccc_gil_release(vm);
        }
        cc_ffi_gate_leave(gate);
    }
    pthread_mutex_lock(&adopted_lock);
    for (ThreadRecord *rec = head, *next; rec; rec = next) {
        next = rec->host_next;
        if (rec->vm) {
            ThreadRecord **cur = &rec->vm->adopted_threads;
            while (*cur != rec)
                cur = &(*cur)->adopted_next;
            *cur = rec->adopted_next;
            release_adopted_storage(rec);
        }
        free(rec);
    }
    pthread_mutex_unlock(&adopted_lock);
}

static void make_adopted_key(void) {
    pthread_key_create(&adopted_key, adopted_thread_exit);
}

// Call with the GIL held.
static ThreadRecord *adopt_thread(VirtualMachine *vm) {
    for (ThreadRecord *rec = t_adopted; rec; rec = rec->host_next)
        if (rec->vm == vm)
            return rec;
    pthread_once(&adopted_once, make_adopted_key);
    ThreadRecord *rec = calloc(1, sizeof(*rec));
    if (!rec)
        return NULL;
    rec->vm          = vm;
    rec->host_thread = pthread_self();
    rec->detached    = 1;
    rec->adopted     = true;
    if (cccc_exec_state_alloc_stack(vm, &rec->exec) != 0) {
        free(rec);
        return NULL;
    }
    rec->tls_size = vm->tls_template_size;
    if (rec->tls_size > 0) {
        if (posix_memalign((void **)&rec->tls_seg, CCCC_MAX_DATA_ALIGN,
                           rec->tls_size) != 0) {
            cccc_exec_state_release_stack(vm, &rec->exec);
            free(rec);
            return NULL;
        }
        memcpy(rec->tls_seg, vm->tls_template, rec->tls_size);
    }
    pthread_mutex_lock(&adopted_lock);
    rec->adopted_next   = vm->adopted_threads;
    vm->adopted_threads = rec;
    rec->host_next      = t_adopted;
    t_adopted           = rec;
    pthread_mutex_unlock(&adopted_lock);
    pthread_setspecific(adopted_key, t_adopted);
    return rec;
}

int cccc_pthread_call_adopted(VirtualMachine *vm, long long fn_value,
                              const CcGuestArgs *a, long long *out_ival,
                              double *out_fval) {
    cccc_gil_acquire(vm);
    ThreadRecord *rec = adopt_thread(vm);
    if (!rec) {
        cccc_gil_release(vm);
        return -1;
    }
    AdoptedRun run;
    adopted_enter(vm, rec, &run);
    int rc = cccc_call_guest_function(vm, fn_value, a, out_ival, out_fval);
    adopted_leave(vm, rec, &run);
    cccc_gil_release(vm);
    return rc;
}

void cccc_pthread_stop_for_teardown(VirtualMachine *vm) {
    if (!t_locals.self || !__atomic_load_n(&vm->teardown_stop, __ATOMIC_ACQUIRE))
        return;
    __atomic_store_n(&t_locals.self->orphaned, 1, __ATOMIC_RELEASE);
    // Teardown owns the VM from the last release: nothing here reads it after.
    for (int depth = vm->gil_depth; depth > 0; depth--)
        cccc_gil_release(vm);
    exit_if_orphaned();
}

void cccc_pthread_orphan_adopted(VirtualMachine *vm) {
    pthread_mutex_lock(&adopted_lock);
    for (ThreadRecord *rec = vm->adopted_threads; rec; rec = rec->adopted_next)
        if (rec->in_callback)
            __atomic_store_n(&rec->orphaned, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&adopted_lock);
}

// An orphaned thread's host call may still be using its stack.
void cccc_pthread_release_adopted(VirtualMachine *vm) {
    pthread_mutex_lock(&adopted_lock);
    for (ThreadRecord *rec = vm->adopted_threads; rec; rec = rec->adopted_next) {
        if (rec->orphaned)
            rec->vm = NULL;
        else
            release_adopted_storage(rec);
    }
    vm->adopted_threads = NULL;
    pthread_mutex_unlock(&adopted_lock);
}

static long long wrap_pthread_create(long long threadp, long long start_fn,
                                     long long arg) {
    VirtualMachine *vm = current_vm();
    if (!vm || !threadp || !start_fn)
        return EINVAL;

    Pc entry = cc_guest_fn_entry(vm, start_fn);
    if (entry == CCCC_INVALID_PC || entry > vm->text_ptr)
        return EINVAL;


    ThreadRecord *rec = calloc(1, sizeof(*rec));
    if (!rec)
        return EAGAIN;
    rec->vm       = vm;
    rec->start_fn = start_fn;
    rec->arg      = (void *)arg;
    rec->epoch    = vm->thread_epoch;
    if (rec->epoch) {
        rec->test_next   = vm->test_threads;
        vm->test_threads = rec;
    }
    if (cccc_exec_state_alloc_stack(vm, &rec->exec) != 0) {
        free(rec);
        return EAGAIN;
    }
    // Per-thread TLS copy initialised from the creator's template.
    // posix_memalign, not malloc: LDTLS3 needs the base itself aligned, not
    // just the offset into it.
    rec->comptime_level        = vm->comptime_depth;
    rec->exec.comptime_depth   = vm->comptime_depth;
    bool        comptime       = rec->comptime_level != 0;
    const char *tmpl  = comptime ? vm->ct_tls_template : vm->tls_template;
    rec->tls_size     = comptime ? vm->ct_tls_template_size
                                 : vm->tls_template_size;
    if (rec->tls_size > 0) {
        rec->tls_seg = NULL;
        if (posix_memalign((void **)&rec->tls_seg, CCCC_MAX_DATA_ALIGN,
                           rec->tls_size) != 0) {
            cccc_exec_state_release_stack(vm, &rec->exec);
            free(rec);
            return EAGAIN;
        }
        memcpy(rec->tls_seg, tmpl, rec->tls_size);
    }
    cccc_exec_state_prepare_call(vm, &rec->exec, entry, arg);
    link_thread(vm, rec);

    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_create(&rec->host_thread, NULL, vm_thread_start, rec);
    acquire_and_restore_gil(vm, &caller_state);

    if (rc != 0) {
        unlink_thread(vm, rec);
        free_thread_record(rec);
        return rc;
    }

    *(void **)threadp = rec;
    return 0;
}

static long long wrap_pthread_join(long long thread, long long retvalp) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = (ThreadRecord *)thread;
    if (!vm || !rec || rec->joined || rec->detached)
        return EINVAL;

    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    void *retval = NULL;
    int   rc     = pthread_join(rec->host_thread, &retval);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc != 0)
        return rc;

    rec->joined = 1;
    if (retvalp) {
        *(void **)retvalp = rec->retval ? rec->retval : retval;
    }
    unlink_thread(vm, rec);
    free_thread_record(rec);
    return 0;
}

static long long wrap_pthread_detach(long long thread) {
    ThreadRecord *rec = (ThreadRecord *)thread;
    if (!rec || rec->joined)
        return EINVAL;
    int rc = pthread_detach(rec->host_thread);
    if (rc == 0) {
        rec->detached = 1;
        if (rec->exited) {
            VirtualMachine *vm = current_vm();
            if (vm)
                unlink_thread(vm, rec);
            free_thread_record(rec);
        }
    }
    return rc;
}

static long long wrap_pthread_exit(long long retval) {
    VirtualMachine *vm = current_vm();
    if (!vm)
        return 0;
    ThreadRecord *rec = current_thread(vm);
    if (rec) {
        rec->retval                  = (void *)retval;
        rec->exited_via_pthread_exit = 1;
    }
    vm->regs[REG_A0] = retval;
    vm->pc           = CCCC_INVALID_PC;
    cccc_thread_exit_begin();
    return 0;
}

static long long wrap_pthread_self(void) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = vm ? current_thread(vm) : NULL;
    return (long long)rec;
}

static long long wrap_pthread_equal(long long a, long long b) {
    return a == b;
}

// Host mutex/cond behind a guest handle. Linked per VM so teardown can free
// the ones the guest never destroyed. The union is first, so a handle pointer
// is also the node. Only touched under the GIL.
struct SyncHandle {
    union {
        pthread_mutex_t mutex;
        pthread_cond_t  cond;
    };
    SyncHandle *prev, *next;
};

static SyncHandle *sync_handle_new(VirtualMachine *vm) {
    SyncHandle *h = calloc(1, sizeof(*h));
    if (!h)
        return NULL;
    h->next = vm->sync_handles;
    if (h->next)
        h->next->prev = h;
    vm->sync_handles = h;
    return h;
}

static void sync_handle_free(VirtualMachine *vm, void *handle) {
    SyncHandle *h = handle;
    if (h->prev)
        h->prev->next = h->next;
    else
        vm->sync_handles = h->next;
    if (h->next)
        h->next->prev = h->prev;
    free(h);
}

static pthread_cond_t *ensure_cond(CCCCUserCond *cond) {
    if (!cond)
        return NULL;
    if (!cond->handle) {
        VirtualMachine *vm   = current_vm();
        SyncHandle     *node = vm ? sync_handle_new(vm) : NULL;
        if (!node)
            return NULL;
        pthread_cond_t *host = &node->cond;
        if (pthread_cond_init(host, NULL) != 0) {
            sync_handle_free(vm, node);
            return NULL;
        }
        cond->handle = host;
        cond->state  = 1;
    }
    return (pthread_cond_t *)cond->handle;
}

static long long wrap_pthread_cond_init(long long condp) {
    CCCCUserCond *cond = (CCCCUserCond *)condp;
    if (!cond)
        return EINVAL;
    if (cond->handle)
        return EBUSY;
    pthread_cond_t *host = ensure_cond(cond);
    return host ? 0 : EAGAIN;
}

static long long wrap_pthread_cond_destroy(long long condp) {
    CCCCUserCond *cond = (CCCCUserCond *)condp;
    if (!cond || !cond->handle)
        return EINVAL;
    int rc = pthread_cond_destroy((pthread_cond_t *)cond->handle);
    if (rc == 0) {
        sync_handle_free(current_vm(), cond->handle);
        cond->handle = NULL;
        cond->state  = 0;
    }
    return rc;
}

static long long wrap_pthread_cond_signal(long long condp) {
    pthread_cond_t *cond = ensure_cond((CCCCUserCond *)condp);
    return cond ? pthread_cond_signal(cond) : EINVAL;
}

static long long wrap_pthread_cond_broadcast(long long condp) {
    pthread_cond_t *cond = ensure_cond((CCCCUserCond *)condp);
    return cond ? pthread_cond_broadcast(cond) : EINVAL;
}

static PthreadKeyRecord *find_key(VirtualMachine *vm, int key) {
    for (PthreadKeyRecord *rec = vm->pthread_keys; rec; rec = rec->next)
        if (rec->key == key)
            return rec;
    return NULL;
}

static long long wrap_pthread_key_create(long long keyp, long long destructor) {
    VirtualMachine *vm = current_vm();
    if (!vm || !keyp)
        return EINVAL;
    PthreadKeyRecord *rec = calloc(1, sizeof(*rec));
    if (!rec)
        return EAGAIN;
    rec->key              = ++vm->pthread_next_key;
    rec->destructor_value = destructor;
    rec->next             = vm->pthread_keys;
    vm->pthread_keys      = rec;
    *(unsigned int *)keyp = (unsigned int)rec->key;
    return 0;
}

static long long wrap_pthread_key_delete(long long key) {
    VirtualMachine   *vm  = current_vm();
    PthreadKeyRecord *rec = vm ? find_key(vm, (int)key) : NULL;
    if (!rec || rec->deleted)
        return EINVAL;
    rec->deleted = 1;
    return 0;
}

static long long wrap_pthread_getspecific(long long key) {
    VirtualMachine *vm     = current_vm();
    ThreadRecord   *thread = vm ? current_thread(vm) : NULL;
    if (!vm || !thread)
        return 0;
    PthreadKeyRecord *keyrec = find_key(vm, (int)key);
    if (!keyrec || keyrec->deleted)
        return 0;
    for (CCCCPthreadValue *value = thread->values; value; value = value->next)
        if (value->key == (int)key)
            return (long long)value->value;
    return 0;
}

static long long wrap_pthread_setspecific(long long key, long long value) {
    VirtualMachine   *vm     = current_vm();
    ThreadRecord     *thread = vm ? current_thread(vm) : NULL;
    PthreadKeyRecord *keyrec = vm ? find_key(vm, (int)key) : NULL;
    if (!thread || !keyrec || keyrec->deleted)
        return EINVAL;
    for (CCCCPthreadValue *cur = thread->values; cur; cur = cur->next) {
        if (cur->key == (int)key) {
            cur->value = (void *)value;
            return 0;
        }
    }
    CCCCPthreadValue *cur = calloc(1, sizeof(*cur));
    if (!cur)
        return ENOMEM;
    cur->key       = (int)key;
    cur->value     = (void *)value;
    cur->next      = thread->values;
    thread->values = cur;
    return 0;
}

// C11 7.26.6.1p2 / 7.26.1p7: on thread exit, for each key whose associated
// value in this thread is non-NULL, call its destructor with that value.
// Re-checked up to TSS_DTOR_ITERATIONS passes since a destructor is allowed
// to tss_set() the same (or another) key again -- the slot is nulled out
// *before* the guest callback runs so a re-set during the callback is picked
// up by the next pass rather than lost or looped on forever. Deleted keys
// (tss_delete/pthread_key_delete) are skipped, matching find_key's existing
// deleted-gate in wrap_pthread_getspecific/setspecific.
//
// Must run mid-vm_eval with the GIL held and rec == vm->active_thread (see
// cccc_call_guest_callback's contract, internal.h) -- the only caller is
// vm_thread_start, before it restores the caller's VM context.
static void run_tss_destructors(VirtualMachine *vm, ThreadRecord *rec) {
    for (int pass = 0; pass < CCCC_TSS_DTOR_ITERATIONS; pass++) {
        int ran_any = 0;
        for (CCCCPthreadValue *value = rec->values; value;
             value                   = value->next) {
            if (!value->value)
                continue;
            PthreadKeyRecord *keyrec = find_key(vm, value->key);
            if (!keyrec || keyrec->deleted || !keyrec->destructor_value)
                continue;
            void *slot_value  = value->value;
            value->value      = NULL;
            long long args[1] = {(long long)slot_value};
            long long ignored;
            cccc_call_guest_callback(vm, keyrec->destructor_value, args, 1,
                                     &ignored);
            /* A faulting destructor doesn't abort the remaining keys, same
               rationale as drain_exit_handlers_nested (stdlib.c). */
            ran_any = 1;
        }
        if (!ran_any)
            break;
    }
}

// Invokes a single TSS/pthread-key destructor from a TOP-LEVEL (non-nested)
// context -- no GIL-held vm_eval on the C stack, so cccc_call_guest_callback
// cannot be used here (see its contract in internal.h). Mirrors the two
// dispatch cases cc_run_atexit_entries (vm.c) already handles for atexit
// handlers in this same kind of context: an FFI token (the destructor is
// itself an already-registered host function taken as a value, e.g.
// tss_create(&key, free) -- an idiomatic and fully valid C11 program) calls
// straight through via cccc_call_native_function; a guest byte offset runs
// via cc_run_at1, a complete top-level VM execution cycle.
// A destructor that is a host function, registered or from a library: calls
// it and returns true. Call with the GIL held.
static bool call_host_destructor(VirtualMachine *vm, long long value,
                                 void *arg) {
    long long argbuf[1] = {(long long)arg};
    if (value <= CCCC_FFI_TOKEN_BASE) {
        int ffi_idx = (int)(CCCC_FFI_TOKEN_BASE - value);
        if (ffi_idx >= 0 && ffi_idx < vm->compiler.ffi_count) {
            ForeignFunc *ff = &vm->compiler.ffi_table[ffi_idx];
            cccc_call_native_function(vm, ff->func_ptr, ff->name, argbuf, 1, 0,
                                      0, 0, 0, ff->is_variadic,
                                      ff->num_fixed_args, NULL, false,
                                      &ff->verdict);
        }
        return true;
    }
    DynamicSymbol *sym = cccc_find_dynamic_symbol(vm, value);
    if (!sym)
        return false;
    cccc_call_native_function(vm, sym->func_ptr, sym->name, argbuf, 1, 0, 0, 0,
                              0, false, 0, NULL, false, &sym->verdict);
    return true;
}

static void call_tss_destructor_top_level(VirtualMachine *vm,
                                          long long       destructor_value,
                                          void           *arg) {
    cccc_gil_acquire(vm);
    bool host = call_host_destructor(vm, destructor_value, arg);
    cccc_gil_release(vm);
    if (host)
        return;
    Pc entry = cc_guest_fn_entry(vm, destructor_value);
    if (entry == CCCC_INVALID_PC || entry > vm->text_ptr)
        return;
    cc_run_at1(vm, entry, arg);
}

// Like run_tss_destructors, for a library thread ending: no guest frame is on
// its stack, so each destructor is a call of its own. Call with the GIL held.
static void run_exit_tss_destructors(VirtualMachine *vm, ThreadRecord *rec) {
    AdoptedRun run;
    adopted_enter(vm, rec, &run);
    for (int pass = 0; pass < CCCC_TSS_DTOR_ITERATIONS; pass++) {
        int ran_any = 0;
        for (CCCCPthreadValue *value = rec->values; value;
             value                   = value->next) {
            if (!value->value)
                continue;
            PthreadKeyRecord *keyrec = find_key(vm, value->key);
            if (!keyrec || keyrec->deleted || !keyrec->destructor_value)
                continue;
            void *slot_value = value->value;
            value->value     = NULL;
            if (!call_host_destructor(vm, keyrec->destructor_value,
                                      slot_value)) {
                CcGuestArgs a = {.ints = {(long long)slot_value}, .nints = 1};
                long long   ival;
                double      fval;
                cccc_call_guest_function(vm, keyrec->destructor_value, &a,
                                         &ival, &fval);
            }
            ran_any = 1;
        }
        if (!ran_any)
            break;
    }
    adopted_leave(vm, rec, &run);
}

// Drains the main thread's TSS/pthread-key destructors after pthread_exit()
// was called ON THE MAIN THREAD -- POSIX/glibc run them in that case, unlike
// a plain `return` from main() (which must NOT run them; see #863 and the
// <threads.h> row in docs/native.md). Called exactly once, from cc_run
// (vm.c) right after cc_run_at(main) returns and before atexit handlers/
// destructors run -- a no-op if pthread_exit() was never called on main.
//
// Same re-check-up-to-CCCC_TSS_DTOR_ITERATIONS / null-before-call structure
// as run_tss_destructors above, just dispatched via
// call_tss_destructor_top_level instead of cccc_call_guest_callback since
// this runs post-GIL-release with no live vm_eval on the C stack.
void cccc_pthread_run_main_tss_destructors(VirtualMachine *vm) {
    if (!vm || !vm->pthread_state)
        return;
    ThreadRecord *main_thread = &vm->pthread_state->main_thread;
    if (!main_thread->exited_via_pthread_exit)
        return;
    main_thread->exited_via_pthread_exit = 0;
    for (int pass = 0; pass < CCCC_TSS_DTOR_ITERATIONS; pass++) {
        int ran_any = 0;
        for (CCCCPthreadValue *value = main_thread->values; value;
             value                   = value->next) {
            if (!value->value)
                continue;
            PthreadKeyRecord *keyrec = find_key(vm, value->key);
            if (!keyrec || keyrec->deleted || !keyrec->destructor_value)
                continue;
            void *slot_value = value->value;
            value->value     = NULL;
            call_tss_destructor_top_level(vm, keyrec->destructor_value,
                                          slot_value);
            ran_any = 1;
        }
        if (!ran_any)
            break;
    }
}

// ---- C11 threads.h wrappers ----
// mtx_t layout is { void *__handle; long __state; int __type; } — the first
// two fields alias CCCCUserMutex so we can cast and reuse ensure_mutex.
// cnd_t layout { void *__handle; long __state; } aliases CCCCUserCond.

#include <sched.h>

static long long wrap_thrd_create(long long thrp, long long func,
                                  long long arg) {
    // thrd_create(thrd_t*, thrd_start_t, void*) — maps to pthread_create with
    // no attrs
    long long rc = wrap_pthread_create(thrp, func, arg);
    if (rc == 0)
        return 0;      // thrd_success
    if (rc == ENOMEM)
        return ENOMEM; // thrd_nomem
    return 1;          // thrd_error
}

static long long wrap_thrd_join(long long thr, long long resp) {
    // thrd_join(thrd_t, int*res) — retval (int) stored in *res
    void     *retval_ptr = NULL;
    long long rv_slot    = (long long)&retval_ptr;
    long long rc         = wrap_pthread_join(thr, rv_slot);
    if (rc != 0)
        return 1; // thrd_error
    if (resp)
        *(int *)resp = (int)(long long)retval_ptr;
    return 0;     // thrd_success
}

static long long wrap_thrd_exit(long long code) {
    return wrap_pthread_exit(code);
}

static long long wrap_thrd_detach(long long thr) {
    long long rc = wrap_pthread_detach(thr);
    return rc == 0 ? 0 : 1;
}

static long long wrap_thrd_yield(void) {
    // #1202: this used to call sched_yield() without releasing the VM's
    // GIL first, unlike every other blocking wrapper here (thrd_sleep just
    // below, mutex/cond wait, thrd_join). sched_yield() only yields the
    // *host* OS thread's CPU slot -- it says nothing about the VM's GIL,
    // which is held for a thread's entire vm_eval run and released only at
    // these explicit points (see include/stdatomic.h's ATOMIC_FLAG_INIT
    // comment for the same invariant stated from the guest side). A thread
    // spinning `while (!atomic_load(&flag)) thrd_yield();` that wins the
    // GIL acquisition race against the thread that would set `flag` used
    // to livelock forever: it happily yielded its own OS CPU slot on every
    // iteration, but never let the *other* simulated thread's vm_eval ever
    // acquire the GIL to make progress. This was timing-dependent (which
    // thread's pthread_mutex_lock call wins the GIL race after main's
    // thrd_join(pub) releases it), so it passed far more often than it
    // failed locally, but reproduced reliably on sr.ht's more contended -j8
    // hardware -- see tests/test_atomic_fence_1188.c, and #1202/#1203 for
    // the multi-hour CI wedges this most likely explains.
    VirtualMachine *vm = current_vm();
    GilPause        caller_state;
    if (!vm) {
        sched_yield();
        return 0;
    }
    save_and_release_gil(vm, &caller_state);
    cccc_gil_let_waiter_in(vm, caller_state.gil_takes);
    acquire_and_restore_gil(vm, &caller_state);
    return 0;
}

static long long wrap_thrd_sleep(long long durp, long long remp) {
    if (!durp)
        return -1;
    VirtualMachine *vm = current_vm();
    GilPause        caller_state;
    if (vm)
        save_and_release_gil(vm, &caller_state);
    int rc = nanosleep((const struct timespec *)durp,
                       remp ? (struct timespec *)remp : NULL);
    if (vm)
        acquire_and_restore_gil(vm, &caller_state);
    return rc == 0 ? 0 : (errno == EINTR ? -1 : -2);
}

static long long wrap_thrd_current(void) {
    return wrap_pthread_self();
}

static long long wrap_thrd_equal(long long a, long long b) {
    return wrap_pthread_equal(a, b);
}

// mtx_t: wraps CCCCUserMutex with an extra type field.
// For mtx_recursive we need PTHREAD_MUTEX_RECURSIVE.
typedef struct {
    void *__handle;
    long  __state;
    int   __type;
} CCCCUserMtx;

static pthread_mutex_t *ensure_mtx(CCCCUserMtx *mtx) {
    if (!mtx)
        return NULL;
    if (mtx->__handle)
        return (pthread_mutex_t *)mtx->__handle;
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    if (mtx->__type == 1) // mtx_recursive
        pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    VirtualMachine *vm   = current_vm();
    SyncHandle     *node = vm ? sync_handle_new(vm) : NULL;
    if (!node) {
        pthread_mutexattr_destroy(&attr);
        return NULL;
    }
    pthread_mutex_t *host = &node->mutex;
    if (pthread_mutex_init(host, &attr) != 0) {
        pthread_mutexattr_destroy(&attr);
        sync_handle_free(vm, node);
        return NULL;
    }
    pthread_mutexattr_destroy(&attr);
    mtx->__handle = host;
    mtx->__state  = 1;
    return host;
}

static long long wrap_mtx_init(long long mtxp, long long type) {
    CCCCUserMtx *mtx = (CCCCUserMtx *)mtxp;
    if (!mtx)
        return 1;
    if (mtx->__handle)
        return 1;
    mtx->__type           = (int)type;
    pthread_mutex_t *host = ensure_mtx(mtx);
    return host ? 0 : 1;
}

static long long wrap_mtx_lock(long long mtxp) {
    VirtualMachine  *vm   = current_vm();
    CCCCUserMtx     *mtx  = (CCCCUserMtx *)mtxp;
    pthread_mutex_t *host = ensure_mtx(mtx);
    if (!vm || !host)
        return 1;
    if (vm->flags & CCCC_THREAD_SAFETY) {
        ThreadRecord *tr = current_thread(vm);
        if (tr && check_lock_safety(vm, tr, (void *)mtxp))
            return EDEADLK;
    }
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_mutex_lock(host);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == 0 && (vm->flags & CCCC_THREAD_SAFETY)) {
        ThreadRecord *tr = current_thread(vm);
        if (tr)
            thread_add_held_lock(tr, (void *)mtxp);
    }
    return rc == 0 ? 0 : 1;
}

static long long wrap_mtx_trylock(long long mtxp) {
    VirtualMachine  *vm   = current_vm();
    CCCCUserMtx     *mtx  = (CCCCUserMtx *)mtxp;
    pthread_mutex_t *host = ensure_mtx(mtx);
    if (!host)
        return 1;
    int rc = pthread_mutex_trylock(host);
    if (rc == EBUSY)
        return EBUSY;
    if (rc == 0 && vm && (vm->flags & CCCC_THREAD_SAFETY)) {
        ThreadRecord *tr = current_thread(vm);
        if (tr)
            thread_add_held_lock(tr, (void *)mtxp);
    }
    return rc == 0 ? 0 : 1;
}

static long long wrap_mtx_timedlock(long long mtxp, long long tsp) {
    VirtualMachine  *vm   = current_vm();
    CCCCUserMtx     *mtx  = (CCCCUserMtx *)mtxp;
    pthread_mutex_t *host = ensure_mtx(mtx);
    if (!vm || !host || !tsp)
        return 1;
    const struct timespec *abs_ts = (const struct timespec *)tsp;
    GilPause               caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc;
#if defined(__linux__)
    rc = pthread_mutex_timedlock(host, abs_ts);
#else
    // macOS lacks pthread_mutex_timedlock; poll with exponential back-off.
    for (;;) {
        rc = pthread_mutex_trylock(host);
        if (rc == 0)
            break;
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec > abs_ts->tv_sec ||
            (now.tv_sec == abs_ts->tv_sec && now.tv_nsec >= abs_ts->tv_nsec)) {
            rc = ETIMEDOUT;
            break;
        }
        struct timespec delay = {0, 1000000}; // 1 ms
        nanosleep(&delay, NULL);
    }
#endif
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == ETIMEDOUT)
        return ETIMEDOUT;
    if (rc == 0 && (vm->flags & CCCC_THREAD_SAFETY)) {
        ThreadRecord *tr = current_thread(vm);
        if (tr)
            thread_add_held_lock(tr, (void *)mtxp);
    }
    return rc == 0 ? 0 : 1;
}

static long long wrap_mtx_unlock(long long mtxp) {
    VirtualMachine *vm  = current_vm();
    CCCCUserMtx    *mtx = (CCCCUserMtx *)mtxp;
    if (!mtx || !mtx->__handle)
        return 1;
    int rc = pthread_mutex_unlock((pthread_mutex_t *)mtx->__handle);
    if (rc == 0 && vm && (vm->flags & CCCC_THREAD_SAFETY)) {
        ThreadRecord *tr = current_thread(vm);
        if (tr)
            thread_remove_held_lock(tr, (void *)mtxp);
    }
    return rc == 0 ? 0 : 1;
}

static long long wrap_mtx_destroy(long long mtxp) {
    CCCCUserMtx *mtx = (CCCCUserMtx *)mtxp;
    if (!mtx || !mtx->__handle)
        return 0;
    pthread_mutex_destroy((pthread_mutex_t *)mtx->__handle);
    sync_handle_free(current_vm(), mtx->__handle);
    mtx->__handle = NULL;
    mtx->__state  = 0;
    return 0;
}

static long long wrap_cnd_init(long long condp) {
    return wrap_pthread_cond_init(condp);
}

static long long wrap_cnd_wait(long long condp, long long mtxp) {
    // cnd_wait(cnd_t*, mtx_t*) — mtx_t aliases CCCCUserMutex at offset 0
    VirtualMachine  *vm    = current_vm();
    CCCCUserMtx     *mtx   = (CCCCUserMtx *)mtxp;
    pthread_cond_t  *cond  = ensure_cond((CCCCUserCond *)condp);
    pthread_mutex_t *mutex = ensure_mtx(mtx);
    if (!vm || !cond || !mutex)
        return 1;
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_cond_wait(cond, mutex);
    acquire_and_restore_gil(vm, &caller_state);
    return rc == 0 ? 0 : 1;
}

static long long wrap_cnd_signal(long long condp) {
    return wrap_pthread_cond_signal(condp);
}

static long long wrap_cnd_broadcast(long long condp) {
    return wrap_pthread_cond_broadcast(condp);
}

static long long wrap_cnd_timedwait(long long condp, long long mtxp,
                                    long long tsp) {
    VirtualMachine  *vm    = current_vm();
    CCCCUserMtx     *mtx   = (CCCCUserMtx *)mtxp;
    pthread_cond_t  *cond  = ensure_cond((CCCCUserCond *)condp);
    pthread_mutex_t *mutex = ensure_mtx(mtx);
    if (!vm || !cond || !mutex || !tsp)
        return 1;
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_cond_timedwait(cond, mutex, (const struct timespec *)tsp);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == ETIMEDOUT)
        return ETIMEDOUT;
    return rc == 0 ? 0 : 1;
}

static long long wrap_cnd_destroy(long long condp) {
    return wrap_pthread_cond_destroy(condp);
}

static long long wrap_tss_create(long long keyp, long long dtor) {
    return wrap_pthread_key_create(keyp, dtor);
}

static long long wrap_tss_get(long long key) {
    return wrap_pthread_getspecific(key);
}

static long long wrap_tss_set(long long key, long long val) {
    long long rc = wrap_pthread_setspecific(key, val);
    return rc == 0 ? 0 : 1;
}

static long long wrap_tss_delete(long long key) {
    return wrap_pthread_key_delete(key);
}

// call_once(once_flag *, void (*)(void)) -- #1088. Used to be a guest-side
// macro (see include/threads.h's own comment on the change); now a real cfunc
// so both backends share one race-free implementation instead of relying on
// the GIL. __atomic_compare_exchange_n makes exactly one caller, among any
// number racing on the same flag, observe the 0->1 transition and run func();
// every other caller either sees it already 1 (already run or in progress)
// or loses the race and returns without running func() itself. Unlike
// call_tss_destructor_top_level/drain_exit_handlers_nested this can't spin-
// wait for a concurrent initializer to finish (C11 doesn't require it to),
// so a caller that loses the race may return before func() completes on
// another thread -- matches the standard's own minimal guarantee (7.26.6.2p2:
// "on return from call_once the completion of the function pointed to by
// func synchronizes with all subsequent calls to call_once with the same
// flag" -- i.e. ordering only, not "func has already run by the time we
// return"). func is a guest function pointer, so it must be invoked through
// cccc_call_guest_callback -- this cfunc is itself running as a nested,
// mid-vm_eval FFI call (GIL held), exactly the context that requires,
// matching drain_exit_handlers_nested (stdlib.c) and run_tss_destructors
// above.
static long long wrap_call_once(long long flagp, long long func) {
    VirtualMachine *vm   = current_vm();
    int            *flag = (int *)flagp;
    if (!vm || !flag)
        return 0;
    int expected = 0;
    if (__atomic_compare_exchange_n(flag, &expected, 1, 0, __ATOMIC_SEQ_CST,
                                    __ATOMIC_SEQ_CST)) {
        long long ignored;
        cccc_call_guest_callback(vm, func, NULL, 0, &ignored);
    }
    return 0;
}

void register_threads_functions(VirtualMachine *vm) {
    cc_register_cfunc(vm, "thrd_create", (void *)wrap_thrd_create, 3, 0);
    cc_register_cfunc(vm, "thrd_join", (void *)wrap_thrd_join, 2, 0);
    cc_register_cfunc(vm, "thrd_exit", (void *)wrap_thrd_exit, 1, 0);
    cc_register_cfunc(vm, "thrd_detach", (void *)wrap_thrd_detach, 1, 0);
    cc_register_cfunc(vm, "thrd_yield", (void *)wrap_thrd_yield, 0, 0);
    cc_register_cfunc(vm, "thrd_sleep", (void *)wrap_thrd_sleep, 2, 0);
    cc_register_cfunc(vm, "thrd_current", (void *)wrap_thrd_current, 0, 0);
    cc_register_cfunc(vm, "thrd_equal", (void *)wrap_thrd_equal, 2, 0);
    cc_register_cfunc(vm, "mtx_init", (void *)wrap_mtx_init, 2, 0);
    cc_register_cfunc(vm, "mtx_lock", (void *)wrap_mtx_lock, 1, 0);
    cc_register_cfunc(vm, "mtx_trylock", (void *)wrap_mtx_trylock, 1, 0);
    cc_register_cfunc(vm, "mtx_timedlock", (void *)wrap_mtx_timedlock, 2, 0);
    cc_register_cfunc(vm, "mtx_unlock", (void *)wrap_mtx_unlock, 1, 0);
    cc_register_cfunc(vm, "mtx_destroy", (void *)wrap_mtx_destroy, 1, 0);
    cc_register_cfunc(vm, "cnd_init", (void *)wrap_cnd_init, 1, 0);
    cc_register_cfunc(vm, "cnd_wait", (void *)wrap_cnd_wait, 2, 0);
    cc_register_cfunc(vm, "cnd_signal", (void *)wrap_cnd_signal, 1, 0);
    cc_register_cfunc(vm, "cnd_broadcast", (void *)wrap_cnd_broadcast, 1, 0);
    cc_register_cfunc(vm, "cnd_timedwait", (void *)wrap_cnd_timedwait, 3, 0);
    cc_register_cfunc(vm, "cnd_destroy", (void *)wrap_cnd_destroy, 1, 0);
    cc_register_cfunc(vm, "tss_create", (void *)wrap_tss_create, 2, 0);
    cc_register_cfunc(vm, "tss_get", (void *)wrap_tss_get, 1, 0);
    cc_register_cfunc(vm, "tss_set", (void *)wrap_tss_set, 2, 0);
    cc_register_cfunc(vm, "tss_delete", (void *)wrap_tss_delete, 1, 0);
    // #1184-adjacent: registered under the private name -- CCCC's own
    // preprocessor already rewrites every guest `call_once` spelling to
    // `__cccc_call_once` via include/threads.h's own #define, so that's
    // the identifier this cfunc actually needs to match at dispatch time
    // (see that header's own comment for why the public name had to move).
    cc_register_cfunc(vm, "__cccc_call_once", (void *)wrap_call_once, 2, 0);
}

// Marks the guest threads created during test `epoch` abandoned, then gives
// them up to grace_ms to end and reaps the ones that did. Returns how many
// are still blocked; those stay flagged and exit as soon as they wake. Call
// with the GIL held once.
int cccc_pthread_reap_abandoned(VirtualMachine *vm, unsigned epoch,
                                int grace_ms) {
    if (!vm || !epoch)
        return 0;
    cccc_pthread_main_reclaim(vm);
    int blocked = 0;
    for (int waited = 0;; waited++) {
        blocked = 0;
        for (ThreadRecord *rec = vm->test_threads; rec; rec = rec->test_next) {
            if (rec->epoch != epoch)
                continue;
            rec->abandoned = 1;
            if (!rec->exited)
                blocked++;
        }
        if (!blocked || waited >= grace_ms)
            break;
        GilPause pause;
        save_and_release_gil(vm, &pause);
        usleep(1000);
        acquire_and_restore_gil(vm, &pause);
    }
    ThreadRecord *rec = vm->test_threads;
    while (rec) {
        ThreadRecord *next = rec->test_next;
        if (rec->epoch == epoch && rec->exited && !rec->detached &&
            !rec->joined) {
            pthread_join(rec->host_thread, NULL);
            rec->joined = 1;
            unlink_thread(vm, rec);
            free_thread_record(rec);
        }
        rec = next;
    }
    return blocked;
}

static bool ended_comptime_running(VirtualMachine *vm, ThreadRecord *main) {
    for (ThreadRecord *t = vm->thread_records; t; t = t->next)
        if (t != main && t->comptime_ended && !t->exited)
            return true;
    return false;
}

void cccc_pthread_cleanup(VirtualMachine *vm) {
    if (!vm)
        return;
    free(vm->main_snapshot);
    vm->main_snapshot = NULL;
    vm->test_threads  = NULL;
    ThreadRecord *main_thread =
        vm->pthread_state ? &vm->pthread_state->main_thread : NULL;
    bool entered = vm->gil_initialized && !cccc_gil_held(vm);
    if (entered)
        cccc_gil_acquire(vm);
    // A thread whose comptime call ended stops when it next takes the GIL.
    for (int waited = 0; entered && waited < CCCC_ENDED_GRACE_MS &&
                         ended_comptime_running(vm, main_thread);
         waited++) {
        cccc_gil_release(vm);
        usleep(1000);
        cccc_gil_acquire(vm);
    }
    bool live_threads = vm->callbacks_orphaned;
    for (ThreadRecord *t = vm->thread_records; t; t = t->next)
        if (t != main_thread && !t->exited)
            live_threads = true;
    // A still-running thread may be blocked on a handle, so leave them.
    SyncHandle *handle = vm->sync_handles;
    while (handle && !live_threads) {
        SyncHandle *next = handle->next;
        free(handle);
        handle = next;
    }
    vm->sync_handles  = NULL;

    ThreadRecord *rec = vm->thread_records;
    while (rec) {
        ThreadRecord *next = rec->next;
        if (rec != main_thread) {
            if (!rec->joined && !rec->detached)
                pthread_detach(rec->host_thread);
            // It keeps its record, the one thing it reads when it wakes.
            if (rec->exited)
                free_thread_record(rec);
            else
                __atomic_store_n(&rec->orphaned, 1, __ATOMIC_RELEASE);
        }
        rec = next;
    }
    if (live_threads)
        cccc_gil_abandon(vm);
    else if (entered)
        cccc_gil_release(vm);
    if (main_thread) {
        CCCCPthreadValue *value = main_thread->values;
        while (value) {
            CCCCPthreadValue *next = value->next;
            free(value);
            value = next;
        }
        main_thread->values = NULL;
        // The main thread's ThreadRecord is embedded in PthreadState (not
        // heap-allocated), so it never goes through free_thread_record --
        // free its host allocations here instead. tls_seg is always NULL for
        // main (its TLS copy lives in vm->current_tls_seg, freed separately
        // in vm.c), so held_locks is the only other field to reclaim.
        free(main_thread->held_locks);
        main_thread->held_locks       = NULL;
        main_thread->held_locks_count = 0;
        main_thread->held_locks_cap   = 0;
    }
    vm->thread_records    = NULL;

    PthreadKeyRecord *key = vm->pthread_keys;
    while (key) {
        PthreadKeyRecord *next = key->next;
        free(key);
        key = next;
    }
    vm->pthread_keys = NULL;

    free(vm->pthread_state);
    vm->pthread_state = NULL;

    free(vm->lock_graph_from);
    free(vm->lock_graph_to);
    vm->lock_graph_from = NULL;
    vm->lock_graph_to   = NULL;
    vm->lock_graph_size = 0;
    vm->lock_graph_cap  = 0;
}
#else
void register_threads_functions(VirtualMachine *vm) {
    (void)vm;
}

void cccc_pthread_cleanup(VirtualMachine *vm) {
    (void)vm;
}

void cccc_pthread_run_main_tss_destructors(VirtualMachine *vm) {
    (void)vm;
}
#endif
