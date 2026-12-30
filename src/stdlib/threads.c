// GIL-backed C11 threads and pthreads for CCCC VM code, on host pthreads.
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1 // pthread_setname_np
#endif
#include "cccc.h"
#include "bytecode.h"
#include "vm_runtime.h"
#include "host.h"
#include "debug.h"
#include "race.h"

#if !defined(_WIN32) && !defined(_WIN64)
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>

// The constants below repeat include/threads.h: this file is compiled apart
// from the guest headers.
#define CCCC_TSS_DTOR_ITERATIONS 4

enum {
    THRD_SUCCESS  = 0,
    THRD_BUSY     = 1,
    THRD_ERROR    = 2,
    THRD_NOMEM    = 3,
    THRD_TIMEDOUT = 4,
};

enum { MTX_RECURSIVE = 1, MTX_TIMED = 2 };

typedef void *(*StartRoutine)(void *);

// The guest's mtx_t and cnd_t. The host mutex or condition variable is a
// SyncHandle, made on first use.
typedef struct {
    void *handle;
    long  state;
    int   type;
} GuestMtx;

typedef struct {
    void *handle;
    long  state;
} GuestCnd;

typedef struct TssValue {
    int              key;
    void            *value;
    struct TssValue *next;
} TssValue;

struct TssKey {
    int key;
    // A guest function or FFI token, not a host pointer: call it through
    // cccc_call_guest_callback.
    long long      destructor_value;
    int            deleted;
    struct TssKey *next;
};

typedef struct CleanupHandler {
    long long              routine; // a guest function or FFI token
    void                  *arg;
    struct CleanupHandler *next;
} CleanupHandler;

struct ThreadRecord {
    pthread_t            host_thread;
    Gil                 *gil; // the VM may be gone before the thread starts
    VirtualMachine      *vm;
    ExecState            exec;
    long long            start_fn;
    void                *arg;
    long long            res; // what the start function or the exit call gave
    int                  vm_rc;
    int                  exited;
    int                  detached;
    int                  joined;
    // Its creator still uses the record, and frees it if `freed` is set.
    bool                 being_created;
    bool                 freed;
    TssValue            *values;
    // pthread_cancel only asks: the thread ends itself at a cancellation point.
    bool                 cancelled; // also read without the GIL, by a sleep
    int                  cancel_state;
    int                  cancel_type;
    CleanupHandler      *cleanups;
    struct ThreadRecord *next;
    // Lock-order tracking (-fthread-safety)
    void **held_locks; // the mutexes and write locks this thread holds
    int    held_locks_count;
    int    held_locks_cap;
    int    race_slot; // race.h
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
    // The thread called thrd_exit rather than returning. Read for the main
    // thread only: cc_run runs its tss destructors after an explicit
    // thrd_exit, not after a plain return from main.
    int exited_via_thrd_exit;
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

struct ThreadState {
    ThreadRecord main_thread;
    // Signalled when a thread ends. Taken with the GIL held or not at all.
    pthread_mutex_t ended_lock;
    pthread_cond_t  ended;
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

static void mark_abandoned(VirtualMachine *vm, ThreadRecord *rec) {
    if (!rec->abandoned) {
        rec->abandoned = 1;
        vm->threads_abandoned++;
    }
}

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
        mark_abandoned(vm, rec);
    }
    return true;
}

bool cccc_thrd_should_abandon(VirtualMachine *vm) {
    return should_abandon(vm, t_locals.self);
}

bool cccc_thrd_is_main(void) {
    return !t_locals.self;
}

static void forget_cancellation(ThreadRecord *rec) {
    for (CleanupHandler *next; rec->cleanups; rec->cleanups = next) {
        next = rec->cleanups->next;
        free(rec->cleanups);
    }
    rec->cancelled    = false;
    rec->cancel_state = PTHREAD_CANCEL_ENABLE;
    rec->cancel_type  = PTHREAD_CANCEL_DEFERRED;
}

static ThreadState *thread_state(VirtualMachine *vm) {
    if (!vm->thread_state) {
        vm->thread_state = calloc(1, sizeof(ThreadState));
        if (!vm->thread_state)
            return NULL;
        vm->thread_state->main_thread.vm = vm;
        forget_cancellation(&vm->thread_state->main_thread);
        pthread_mutex_init(&vm->thread_state->ended_lock, NULL);
        pthread_cond_init(&vm->thread_state->ended, NULL);
    }
    return vm->thread_state;
}

static ThreadRecord *current_thread(VirtualMachine *vm) {
    ThreadState *state = thread_state(vm);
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
void cccc_thrd_main_park(VirtualMachine *vm) {
    if (t_locals.self)
        return;
    MainSnapshot *snap = vm->main_snapshot;
    if (!snap && !(snap = vm->main_snapshot = calloc(1, sizeof(*snap))))
        return;
    cccc_exec_state_save(vm, &snap->exec);
    snap->active   = vm->active_thread;
    snap->released = 1;
}

// Main is leaving a top-level run that other threads may outlive: the
// program's own, or a library's with one of its callbacks.
void cccc_thrd_main_unwinding(VirtualMachine *vm) {
    if (vm->thread_records || vm->compiler.ffi_closures.used)
        cccc_thrd_main_park(vm);
}

// Start of a top-level run on main: a worker that ran since main last held
// the GIL left its own stack, TLS and epochs in the VM's fields.
void cccc_thrd_main_reclaim(VirtualMachine *vm) {
    ThreadState *state = t_locals.self ? NULL : thread_state(vm);
    if (state) {
        state->main_thread.host_thread = pthread_self();
        forget_cancellation(&state->main_thread);
    }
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
    pause->gil           = vm->gil_mutex;
    cccc_exec_state_save(vm, &pause->exec);
    main_released(vm, self, &pause->exec);
    pause->gil_takes = cccc_gil_release_held(vm);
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
    unsigned takes = cccc_gil_take_held(vm, pause->gil);
    // The VM's state is someone else's now: leave before restoring this one,
    // handing the record what it owns so cleanup frees it.
    if (self && self->comptime_ended) {
        self->exec = pause->exec;
        longjmp(*t_ended_jmp, 1);
    }
    // Unless no other thread has had the GIL since, which leaves the VM as
    // this thread left it.
    if (takes != pause->gil_takes + 1) {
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
    cc_race_release(vm, NULL);
    release_gil_as(vm, &call->pause, locals->self);
}

void cccc_host_call_end(VirtualMachine *vm, CcHostCall *call) {
    ThreadLocals *locals = &t_locals;
    acquire_gil_as(vm, &call->pause, locals->self);
    cc_race_acquire(vm, NULL);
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

bool cccc_thrd_any_live(VirtualMachine *vm) {
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if (!rec->exited)
            return true;
    return false;
}

void cccc_thrd_end_comptime(VirtualMachine *vm, int level) {
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if (!rec->exited && rec->comptime_level >= level)
            rec->comptime_ended = true;
}

// The record stays linked, so a handle comptime code kept is still known: a
// later join of it fails.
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

static void free_race_and_tls(ThreadRecord *rec) {
    cc_race_forget(rec->vm, rec->tls_seg, rec->tls_size);
    cc_race_thread_end(rec->vm, rec->race_slot);
    free(rec->tls_seg);
    rec->tls_seg = NULL;
}

static void free_thread_record(ThreadRecord *rec) {
    if (!rec)
        return;
    if (rec->being_created) {
        rec->freed = true;
        return;
    }
    if (rec->epoch && rec->vm) {
        ThreadRecord **cur = &rec->vm->test_threads;
        while (*cur && *cur != rec)
            cur = &(*cur)->test_next;
        if (*cur)
            *cur = rec->test_next;
    }
    TssValue *value = rec->values;
    while (value) {
        TssValue *next = value->next;
        free(value);
        value = next;
    }
    free(rec->held_locks);
    forget_cancellation(rec);
    free_race_and_tls(rec);
    cccc_exec_state_release_stack(rec->vm, &rec->exec);
    free(rec);
}

// ---------------------------------------------------------------------------
// Thread-safety helpers (CCCC_THREAD_SAFETY)
// ---------------------------------------------------------------------------

int cccc_thrd_race_slot(VirtualMachine *vm) {
    return vm->active_thread ? vm->active_thread->race_slot : 0;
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

static void lock_graph_forget(VirtualMachine *vm, void *mutex) {
    int kept = 0;
    for (int i = 0; i < vm->lock_graph_size; i++) {
        if (vm->lock_graph_from[i] == mutex || vm->lock_graph_to[i] == mutex)
            continue;
        vm->lock_graph_from[kept] = vm->lock_graph_from[i];
        vm->lock_graph_to[kept]   = vm->lock_graph_to[i];
        kept++;
    }
    vm->lock_graph_size = kept;
}

static bool holds_lock(const ThreadRecord *tr, const void *lock) {
    for (int i = 0; i < tr->held_locks_count; i++)
        if (tr->held_locks[i] == lock)
            return true;
    return false;
}

static void report_double_lock(const ThreadRecord *tr, const void *mutex) {
    fprintf(stderr,
            "\n====== DEADLOCK: double-lock detected ======\n"
            "Thread %p attempted to lock mutex %p a second time\n"
            "without an intervening unlock (non-recursive mutex).\n"
            "============================================\n",
            (const void *)tr, mutex);
}

// For each lock held, reports it when some thread took the two the other way
// round, and records this order.
static void check_lock_order(VirtualMachine *vm, ThreadRecord *tr,
                             void *lock) {
    for (int i = 0; i < tr->held_locks_count; i++) {
        void *held = tr->held_locks[i];
        if (lock_graph_has_edge(vm, lock, held)) {
            fprintf(stderr,
                    "\n====== LOCK ORDER INVERSION detected ======\n"
                    "Thread %p is acquiring mutex %p while holding %p,\n"
                    "but another thread previously acquired them in the "
                    "opposite order.\nThis is a potential deadlock.\n"
                    "===========================================\n",
                    (void *)tr, lock, held);
        }
        lock_graph_add_edge(vm, held, lock);
    }
}

static bool run_tss_destructors(VirtualMachine *vm, ThreadRecord *rec);

static void thread_ended(VirtualMachine *vm, ThreadRecord *rec) {
    rec->exited        = 1;
    ThreadState *state = vm->thread_state;
    if (!state)
        return;
    pthread_mutex_lock(&state->ended_lock);
    pthread_cond_broadcast(&state->ended);
    pthread_mutex_unlock(&state->ended_lock);
}

// Lets the GIL go until a thread ends. Holding `ended_lock` from before the
// GIL goes means that no end is missed.
static void wait_thread_end(VirtualMachine *vm) {
    ThreadState *state = vm->thread_state;
    GilPause     pause;
    pthread_mutex_lock(&state->ended_lock);
    save_and_release_gil(vm, &pause);
    pthread_cond_wait(&state->ended, &state->ended_lock);
    pthread_mutex_unlock(&state->ended_lock);
    acquire_and_restore_gil(vm, &pause);
}

static void *vm_thread_start(void *arg) {
    ThreadRecord   *rec = arg;
    VirtualMachine *vm  = rec->vm;

    // The host would end the thread with the GIL held.
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    t_locals.self = rec;
    cccc_interrupt_thread_begin(vm);
    jmp_buf ended;
    t_ended_jmp = &ended;
    if (setjmp(ended) != 0)
        return end_comptime_thread(vm, rec);
    exit_if_orphaned();
    cccc_unwind_hold_begin();
    cccc_gil_take_held(vm, rec->gil);
    cccc_unwind_hold_end();
    // Its creator may not have run since: the thread can already use its handle.
    rec->host_thread = pthread_self();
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
    if (cccc_thrd_should_abandon(vm)) {
        cccc_thread_exit_begin();
        vm->regs[REG_A0] = 0;
        vm->pc           = CCCC_INVALID_PC;
    }
    // vm_eval's value is the start function's own return (REG_A0) on a clean
    // return; only reaching the sentinel pc says the thread did not trap.
    // A compile error in a comptime thread unwinds to its own handler.
    CcUnwindPoint unwind;
    cccc_unwind_point_save(vm, &unwind);
    long long    *stack_top = vm->sp;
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
    cc_debug_frames_ended(vm, vm->initial_sp, false);
    bool callback_faulted = cccc_thread_faulted();
    // Before the TSS destructors, which call back into the guest.
    cccc_thread_exit_end();
    cccc_heap_marks_unwind_thread(vm);
    rec->vm_rc  = errored || callback_faulted ? -1
                  : vm->pc == CCCC_INVALID_PC ? 0
                                              : (rc ? rc : -1);
    if (rec->vm_rc && rec->comptime_level)
        comptime_thread_failed(vm, rec);
    // thrd_exit recorded its code; REG_A0 may be a restored callback frame's.
    if (!rec->exited_via_thrd_exit)
        rec->res = vm->regs[REG_A0];
    if (rec->vm_rc && !rec->comptime_level) {
        // The fault may be an overflow of this stack.
        vm->sp = vm->bp = stack_top;
        cccc_thread_fault_report(vm, false);
    }
    // The destructors run while active_thread, current_tls_seg and sp/bp are
    // still this thread's, which cccc_call_guest_callback needs. The thread
    // counts as live until they return: a thrd_detach in between must not
    // free the record.
    if (!rec->abandoned && run_tss_destructors(vm, rec) && !rec->comptime_level)
        cccc_thread_fault_report(vm, false);
    cc_debug_forget_memory(vm, rec->tls_seg, rec->tls_size);
    thread_ended(vm, rec);
    cccc_exec_state_save(vm, &rec->exec);
    vm->active_thread    = saved_active;
    vm->current_tls_seg  = saved_tls_seg;
    vm->current_tls_size = saved_tls_size;

    if (rec->detached) {
        unlink_thread(vm, rec);
        free_thread_record(rec);
        cccc_gil_release(vm);
        return NULL;
    }

    cccc_gil_release(vm);
    return NULL;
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
    TssValue *value = rec->values;
    while (value) {
        TssValue *next = value->next;
        free(value);
        value = next;
    }
    rec->values = NULL;
    free(rec->held_locks);
    rec->held_locks = NULL;
    forget_cancellation(rec);
    free_race_and_tls(rec);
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
    cc_race_acquire(vm, NULL);
}

static void adopted_leave(VirtualMachine *vm, ThreadRecord *rec,
                          const AdoptedRun *run) {
    // The thread's exit frees its storage without the GIL.
    cc_debug_forget_memory(vm, rec->tls_seg, rec->tls_size);
    cc_race_release(vm, NULL);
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
    for (const TssValue *value = rec->values; value; value = value->next)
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
    forget_cancellation(rec);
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
    rec->race_slot = cc_race_thread_new(vm, true);
    pthread_mutex_lock(&adopted_lock);
    rec->adopted_next   = vm->adopted_threads;
    vm->adopted_threads = rec;
    rec->host_next      = t_adopted;
    t_adopted           = rec;
    pthread_mutex_unlock(&adopted_lock);
    pthread_setspecific(adopted_key, t_adopted);
    return rec;
}

void cccc_thrd_call_adopted(VirtualMachine *vm, long long fn_value,
                            const CcArgs *a, long long *out_ival,
                            double *out_fval) {
    int host_cancel_state;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &host_cancel_state);
    cccc_gil_acquire_for_host(vm);
    ThreadRecord *rec = adopt_thread(vm);
    if (!rec) {
        fprintf(stderr, "error: out of memory for a library thread's stack\n");
        fflush(NULL);
        _exit(255);
    }
    AdoptedRun run;
    adopted_enter(vm, rec, &run);
    cccc_call_guest_function(vm, fn_value, a, out_ival, out_fval);
    if (cccc_thread_take_fault())
        cccc_thread_fault_report(vm, true);
    adopted_leave(vm, rec, &run);
    forget_cancellation(rec);
    cccc_gil_release(vm);
    pthread_setcancelstate(host_cancel_state, NULL);
}

void cccc_thrd_stop_for_teardown(VirtualMachine *vm) {
    if (!t_locals.self || !__atomic_load_n(&vm->teardown_stop, __ATOMIC_ACQUIRE))
        return;
    __atomic_store_n(&t_locals.self->orphaned, 1, __ATOMIC_RELEASE);
    // Teardown owns the VM from the last release: nothing here reads it after.
    for (int depth = vm->gil_depth; depth > 0; depth--)
        cccc_gil_release(vm);
    exit_if_orphaned();
}

void cccc_thrd_orphan_adopted(VirtualMachine *vm) {
    pthread_mutex_lock(&adopted_lock);
    for (ThreadRecord *rec = vm->adopted_threads; rec; rec = rec->adopted_next)
        if (rec->in_callback)
            __atomic_store_n(&rec->orphaned, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&adopted_lock);
}

// An orphaned thread's host call may still be using its stack.
void cccc_thrd_release_adopted(VirtualMachine *vm) {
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

// The record behind a C11 handle the guest passed. NULL for one never made here
// or already freed.
static ThreadRecord *find_thread(VirtualMachine *vm, long long handle) {
    ThreadState *state = thread_state(vm);
    if (state && (long long)&state->main_thread == handle)
        return &state->main_thread;
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if ((long long)rec == handle)
            return rec;
    return NULL;
}

// The same for a pthread handle. NULL for a library's own thread.
static ThreadRecord *find_pthread(VirtualMachine *vm, pthread_t thread) {
    ThreadState *state = thread_state(vm);
    if (state && pthread_equal(state->main_thread.host_thread, thread))
        return &state->main_thread;
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if (pthread_equal(rec->host_thread, thread))
            return rec;
    return NULL;
}

// The debugger compiles expressions on the paused thread, and the default stack
// of a macOS thread is only 512 KB.
#define DEBUGGED_THREAD_STACK ((size_t)8 << 20)

// Starts a guest thread and returns 0 or an errno value. `*handle` is the C11
// handle and `*host` the pthread one; either may be NULL, and so may `attr`.
static int create_thread(VirtualMachine *vm, long long func, long long arg,
                         pthread_attr_t *attr, void **handle,
                         pthread_t *host) {
    Pc entry = func ? cc_guest_fn_entry(vm, func) : CCCC_INVALID_PC;
    if (entry == CCCC_INVALID_PC || entry > vm->text_ptr)
        return EINVAL;

    ThreadRecord *rec = calloc(1, sizeof(*rec));
    if (!rec)
        return ENOMEM;
    rec->vm       = vm;
    rec->gil      = vm->gil_mutex;
    rec->start_fn = func;
    forget_cancellation(rec);
    rec->arg      = (void *)arg;
    // A thread's threads go with it: a hook's may start one during a test.
    const ThreadRecord *self = t_locals.self;
    rec->epoch = self && self->epoch ? self->epoch : vm->thread_epoch;
    if (cccc_exec_state_alloc_stack(vm, &rec->exec) != 0) {
        free(rec);
        return ENOMEM;
    }
    // The thread's TLS copy starts from the creator's template. LDTLS3 needs
    // the base itself aligned, not just the offset into it.
    rec->comptime_level      = vm->comptime_depth;
    rec->exec.comptime_depth = vm->comptime_depth;
    bool        comptime     = rec->comptime_level != 0;
    const char *tmpl = comptime ? vm->ct_tls_template : vm->tls_template;
    rec->tls_size    = comptime ? vm->ct_tls_template_size
                                : vm->tls_template_size;
    if (rec->tls_size > 0) {
        rec->tls_seg = NULL;
        if (posix_memalign((void **)&rec->tls_seg, CCCC_MAX_DATA_ALIGN,
                           rec->tls_size) != 0) {
            cccc_exec_state_release_stack(vm, &rec->exec);
            free(rec);
            return ENOMEM;
        }
        memcpy(rec->tls_seg, tmpl, rec->tls_size);
    }
    cccc_exec_state_prepare_call(vm, &rec->exec, entry, arg);
    if (rec->epoch) {
        rec->test_next   = vm->test_threads;
        vm->test_threads = rec;
    }
    int detach_state = PTHREAD_CREATE_JOINABLE;
    if (attr)
        pthread_attr_getdetachstate(attr, &detach_state);
    rec->detached = detach_state == PTHREAD_CREATE_DETACHED;
    link_thread(vm, rec);
    rec->race_slot = cc_race_thread_new(vm, false);

    pthread_attr_t debug_attr;
    bool           debugged = (vm->flags & CCCC_ENABLE_DEBUGGER) != 0;
    bool           own_attr = debugged && !attr &&
                    pthread_attr_init(&debug_attr) == 0;
    if (own_attr)
        attr = &debug_attr;
    size_t stack_size;
    if (debugged && attr &&
        pthread_attr_getstacksize(attr, &stack_size) == 0 &&
        stack_size < DEBUGGED_THREAD_STACK)
        pthread_attr_setstacksize(attr, DEBUGGED_THREAD_STACK);

    pthread_t thread;
    rec->being_created = true;
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_create(&thread, attr, vm_thread_start, rec);
    acquire_and_restore_gil(vm, &caller_state);
    rec->being_created = false;
    if (own_attr)
        pthread_attr_destroy(&debug_attr);

    if (rc != 0) {
        unlink_thread(vm, rec);
        free_thread_record(rec);
        return rc;
    }
    if (handle)
        *handle = rec;
    if (host)
        *host = thread;
    if (rec->freed)
        free_thread_record(rec);
    else
        rec->host_thread = thread;
    return 0;
}

static long long wrap_thrd_create(long long thrp, long long func,
                                  long long arg) {
    VirtualMachine *vm = current_vm();
    if (!vm || !thrp)
        return THRD_ERROR;
    int rc = create_thread(vm, func, arg, NULL, (void **)thrp, NULL);
    return rc == 0 ? THRD_SUCCESS : rc == ENOMEM ? THRD_NOMEM : THRD_ERROR;
}

// Joins a thread of the program: 0 or an errno value.
static int join_thread(VirtualMachine *vm, ThreadRecord *rec,
                       long long *result) {
    if (rec == current_thread(vm))
        return EDEADLK;
    if (rec->joined || rec->detached)
        return EINVAL;
    // Claimed before the GIL goes: a second joiner is turned away.
    rec->joined = 1;
    if (rec == &vm->thread_state->main_thread) {
        // Its host thread goes on to end the program.
        while (!rec->exited)
            wait_thread_end(vm);
        cc_race_acquire(vm, rec);
        *result = rec->res;
        return 0;
    }
    pthread_t thread = rec->host_thread; // the thread itself sets it too
    GilPause  caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_join(thread, NULL);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc != 0) {
        rec->joined = 0;
        return rc;
    }
    cc_race_thread_join(vm, rec->race_slot);
    *result = rec->res;
    unlink_thread(vm, rec);
    free_thread_record(rec);
    return 0;
}

static int detach_thread(VirtualMachine *vm, ThreadRecord *rec) {
    if (rec->joined || rec->detached)
        return EINVAL;
    if (rec != &vm->thread_state->main_thread) {
        int rc = pthread_detach(rec->host_thread);
        if (rc != 0)
            return rc;
    }
    rec->detached = 1;
    if (rec->exited && rec != &vm->thread_state->main_thread) {
        unlink_thread(vm, rec);
        free_thread_record(rec);
    }
    return 0;
}

static long long wrap_thrd_join(long long thr, long long resp) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = vm ? find_thread(vm, thr) : NULL;
    long long       result;
    if (!rec || join_thread(vm, rec, &result) != 0)
        return THRD_ERROR;
    if (resp)
        *(int *)resp = (int)result;
    return THRD_SUCCESS;
}

static long long wrap_thrd_detach(long long thr) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = vm ? find_thread(vm, thr) : NULL;
    return rec && detach_thread(vm, rec) == 0 ? THRD_SUCCESS : THRD_ERROR;
}

// Runs the thread's cleanup handlers, newest first, on the frames it ends in.
static void run_cleanups(VirtualMachine *vm, ThreadRecord *rec) {
    rec->cancel_state = PTHREAD_CANCEL_DISABLE;
    while (rec->cleanups && !cccc_thread_exiting()) {
        CleanupHandler handler = *rec->cleanups;
        free(rec->cleanups);
        rec->cleanups = handler.next;
        long long arg = (long long)handler.arg, ignored;
        cccc_call_guest_callback(vm, handler.routine, &arg, 1, &ignored);
    }
}

// Ends the calling thread, or on a library's thread the current callback.
static void exit_thread(VirtualMachine *vm, long long result) {
    ThreadRecord *rec = current_thread(vm);
    if (rec) {
        run_cleanups(vm, rec);
        rec->res                  = result;
        rec->exited_via_thrd_exit = 1;
    }
    vm->regs[REG_A0] = 0; // the program's status, if this is main
    vm->pc           = CCCC_INVALID_PC;
    cccc_thread_exit_begin();
}

static bool cancel_pending(const ThreadRecord *rec) {
    return rec && __atomic_load_n(&rec->cancelled, __ATOMIC_ACQUIRE) &&
           rec->cancel_state == PTHREAD_CANCEL_ENABLE;
}

// Ends the calling thread if it has been cancelled.
static bool end_if_cancelled(VirtualMachine *vm) {
    ThreadRecord *rec = vm->cancel_used ? current_thread(vm) : NULL;
    if (!cancel_pending(rec) || cccc_thread_exiting())
        return false;
    cc_race_acquire(vm, &rec->cancelled);
    exit_thread(vm, (long long)PTHREAD_CANCELED);
    return true;
}

// How long a sleep or a condition wait goes on before it looks for a
// cancellation, in a program that uses pthread_cancel.
#define CANCEL_SLICE_NS 20000000L

static bool timespec_less(const struct timespec *a, const struct timespec *b) {
    return a->tv_sec != b->tv_sec ? a->tv_sec < b->tv_sec
                                  : a->tv_nsec < b->tv_nsec;
}

// nanosleep, but 0 as soon as the calling thread is cancelled, and EINTR when
// cc_interrupt asks for it: its signal can fall between two slices. Runs without
// the GIL, on the thread's own record.
static int cancellable_nanosleep(const struct timespec *wait,
                                 struct timespec       *left) {
    ThreadRecord   *rec = t_locals.self;
    VirtualMachine *vm  = rec ? NULL : current_vm();
    if (!rec) {
        if (vm && vm->thread_state)
            rec = &vm->thread_state->main_thread;
    }
    struct timespec rest = *wait;
    const struct timespec slice = {0, CANCEL_SLICE_NS};
    if (rest.tv_sec < 0 || rest.tv_nsec < 0 || rest.tv_nsec >= 1000000000L)
        return nanosleep(wait, left);
    while (timespec_less(&slice, &rest)) {
        if (cancel_pending(rec))
            return 0;
        if (vm && __atomic_load_n(&vm->interrupt_requested, __ATOMIC_ACQUIRE)) {
            if (left)
                *left = rest;
            errno = EINTR;
            return -1;
        }
        struct timespec slept_short = {0, 0};
        int             rc = nanosleep(&slice, &slept_short), err = errno;
        long            slept = CANCEL_SLICE_NS -
                     (rc ? slept_short.tv_sec * 1000000000L + slept_short.tv_nsec
                                     : 0);
        rest.tv_nsec -= slept;
        if (rest.tv_nsec < 0) {
            rest.tv_nsec += 1000000000L;
            rest.tv_sec--;
        }
        if (rc != 0) {
            if (left)
                *left = rest;
            errno = err;
            return rc;
        }
    }
    return nanosleep(&rest, left);
}

static unsigned cancellable_sleep(unsigned seconds) {
    struct timespec wait = {seconds, 0}, left = {0, 0};
    if (cancellable_nanosleep(&wait, &left) == 0)
        return 0;
    return (unsigned)left.tv_sec + (left.tv_nsec >= 500000000L);
}

static int cancellable_usleep(useconds_t us) {
    struct timespec wait = {us / 1000000, (long)(us % 1000000) * 1000};
    return cancellable_nanosleep(&wait, NULL);
}

// The host calls that are cancellation points: those that can block, looked at
// only before they start, so that nothing they read is lost.
static bool is_cancel_point(const char *name) {
    static const char *const names[] = {
        "accept",  "close",  "connect", "creat",    "fcntl",      "fdatasync",
        "fsync",   "lockf",  "msync",   "open",     "openat",     "pause",
        "poll",    "pread",  "pselect", "pwrite",   "read",       "readv",
        "recv",    "recvfrom", "recvmsg", "select", "sem_wait",   "send",
        "sendmsg", "sendto", "sigsuspend", "sigwait", "system",   "tcdrain",
        "wait",    "waitid", "waitpid", "write",    "writev",
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (*name == *names[i] && !strcmp(name, names[i]))
            return true;
    return false;
}

bool cccc_thrd_cancel_point(VirtualMachine *vm, const char *name,
                            void **func_ptr) {
    void *sleeper = !strcmp(name, "sleep")       ? (void *)cancellable_sleep
                    : !strcmp(name, "usleep")    ? (void *)cancellable_usleep
                    : !strcmp(name, "nanosleep") ? (void *)cancellable_nanosleep
                                                 : NULL;
    if (!sleeper && !is_cancel_point(name))
        return false;
    if (end_if_cancelled(vm))
        return true;
    if (sleeper)
        *func_ptr = sleeper;
    return false;
}

bool cccc_thrd_cancel_after_sleep(VirtualMachine *vm) {
    return end_if_cancelled(vm);
}

static long long wrap_thrd_exit(long long code) {
    VirtualMachine *vm = current_vm();
    if (vm)
        exit_thread(vm, code);
    return 0;
}

static long long wrap_thrd_current(void) {
    VirtualMachine *vm  = current_vm();
    return vm ? (long long)current_thread(vm) : 0;
}

static long long wrap_thrd_equal(long long a, long long b) {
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

static pthread_cond_t *ensure_cond(GuestCnd *cond) {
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

// A cnd_t from automatic storage holds garbage, so init never reads the handle.
static long long wrap_cnd_init(long long condp) {
    GuestCnd *cond = (GuestCnd *)condp;
    if (!cond)
        return THRD_ERROR;
    cond->handle = NULL;
    return ensure_cond(cond) ? THRD_SUCCESS : THRD_NOMEM;
}

static long long wrap_cnd_destroy(long long condp) {
    GuestCnd *cond = (GuestCnd *)condp;
    if (!cond || !cond->handle)
        return 0;
    if (pthread_cond_destroy((pthread_cond_t *)cond->handle) == 0) {
        sync_handle_free(current_vm(), cond->handle);
        cond->handle = NULL;
        cond->state  = 0;
    }
    return 0;
}

static long long wrap_cnd_signal(long long condp) {
    pthread_cond_t *cond = ensure_cond((GuestCnd *)condp);
    return cond && pthread_cond_signal(cond) == 0 ? THRD_SUCCESS : THRD_ERROR;
}

static long long wrap_cnd_broadcast(long long condp) {
    pthread_cond_t *cond = ensure_cond((GuestCnd *)condp);
    return cond && pthread_cond_broadcast(cond) == 0 ? THRD_SUCCESS
                                                     : THRD_ERROR;
}

static TssKey *find_key(VirtualMachine *vm, int key) {
    for (TssKey *rec = vm->tss_keys; rec; rec = rec->next)
        if (rec->key == key)
            return rec;
    return NULL;
}

static long long wrap_tss_create(long long keyp, long long dtor) {
    VirtualMachine *vm = current_vm();
    if (!vm || !keyp)
        return THRD_ERROR;
    TssKey *rec = calloc(1, sizeof(*rec));
    if (!rec)
        return THRD_NOMEM;
    rec->key              = ++vm->tss_next_key;
    rec->destructor_value = dtor;
    rec->next             = vm->tss_keys;
    vm->tss_keys          = rec;
    *(unsigned int *)keyp = (unsigned int)rec->key;
    return THRD_SUCCESS;
}

static long long wrap_tss_delete(long long key) {
    VirtualMachine *vm  = current_vm();
    TssKey         *rec = vm ? find_key(vm, (int)key) : NULL;
    if (rec)
        rec->deleted = 1;
    return 0;
}

static long long wrap_tss_get(long long key) {
    VirtualMachine *vm     = current_vm();
    ThreadRecord   *thread = vm ? current_thread(vm) : NULL;
    if (!vm || !thread)
        return 0;
    TssKey *keyrec = find_key(vm, (int)key);
    if (!keyrec || keyrec->deleted)
        return 0;
    for (TssValue *value = thread->values; value; value = value->next)
        if (value->key == (int)key)
            return (long long)value->value;
    return 0;
}

static long long wrap_tss_set(long long key, long long value) {
    VirtualMachine *vm     = current_vm();
    ThreadRecord   *thread = vm ? current_thread(vm) : NULL;
    TssKey         *keyrec = vm ? find_key(vm, (int)key) : NULL;
    if (!thread || !keyrec || keyrec->deleted)
        return THRD_ERROR;
    for (TssValue *cur = thread->values; cur; cur = cur->next) {
        if (cur->key == (int)key) {
            cur->value = (void *)value;
            return THRD_SUCCESS;
        }
    }
    TssValue *cur = calloc(1, sizeof(*cur));
    if (!cur)
        return THRD_NOMEM;
    cur->key       = (int)key;
    cur->value     = (void *)value;
    cur->next      = thread->values;
    thread->values = cur;
    return THRD_SUCCESS;
}

// On thread exit, calls the destructor of each key with a non-NULL value,
// repeating up to TSS_DTOR_ITERATIONS passes because a destructor may set a
// key again. A slot is cleared before its destructor runs, and deleted keys
// are skipped.
//
// Runs mid-vm_eval with the GIL held and rec == vm->active_thread (the
// cccc_call_guest_callback contract in internal.h); the only caller is
// vm_thread_start.
// Returns whether a destructor faulted.
static bool run_tss_destructors(VirtualMachine *vm, ThreadRecord *rec) {
    bool faulted = false;
    for (int pass = 0; pass < CCCC_TSS_DTOR_ITERATIONS; pass++) {
        int ran_any = 0;
        for (TssValue *value = rec->values; value;
             value                   = value->next) {
            if (!value->value)
                continue;
            TssKey *keyrec = find_key(vm, value->key);
            if (!keyrec || keyrec->deleted || !keyrec->destructor_value)
                continue;
            void *slot_value  = value->value;
            value->value      = NULL;
            long long args[1] = {(long long)slot_value};
            long long ignored;
            cccc_call_guest_callback(vm, keyrec->destructor_value, args, 1,
                                     &ignored);
            // The remaining keys' destructors still run.
            faulted |= cccc_thread_take_fault();
            ran_any  = 1;
        }
        if (!ran_any)
            break;
    }
    return faulted;
}

// A destructor that is a host function, registered or from a library (as in
// tss_create(&key, free)): calls it and returns true. Call with the GIL held.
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

// Calls one destructor with no vm_eval on the C stack, which rules out
// cccc_call_guest_callback: a host function directly, a guest function through
// cc_run_at1.
static void call_tss_destructor_top_level(VirtualMachine *vm,
                                          long long       destructor_value,
                                          void           *arg) {
    bool entered = cccc_main_enter(vm);
    bool host    = call_host_destructor(vm, destructor_value, arg);
    cccc_main_leave(vm, entered);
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
    bool faulted = false;
    for (int pass = 0; pass < CCCC_TSS_DTOR_ITERATIONS; pass++) {
        int ran_any = 0;
        for (TssValue *value = rec->values; value;
             value                   = value->next) {
            if (!value->value)
                continue;
            TssKey *keyrec = find_key(vm, value->key);
            if (!keyrec || keyrec->deleted || !keyrec->destructor_value)
                continue;
            void *slot_value = value->value;
            value->value     = NULL;
            if (!call_host_destructor(vm, keyrec->destructor_value,
                                      slot_value)) {
                CcArgs a = {.ints = {(long long)slot_value}, .nints = 1};
                long long   ival;
                double      fval;
                cccc_call_guest_function(vm, keyrec->destructor_value, &a,
                                         &ival, &fval);
                faulted |= cccc_thread_take_fault();
            }
            ran_any = 1;
        }
        if (!ran_any)
            break;
    }
    if (faulted)
        cccc_thread_fault_report(vm, true);
    adopted_leave(vm, rec, &run);
}

static bool program_thread_live(VirtualMachine *vm) {
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if (!rec->exited && !rec->comptime_level)
            return true;
    return false;
}

// When main ended with thrd_exit: runs its tss destructors, then waits for the
// program's other threads. A plain return from main does neither. Called once
// from cc_run, after
// cc_run_at(main) returns and before the atexit handlers.
//
// Like run_tss_destructors, but no vm_eval is on the C stack, so each
// destructor goes through call_tss_destructor_top_level.
void cccc_thrd_finish_main(VirtualMachine *vm) {
    if (!vm || !vm->thread_state)
        return;
    ThreadRecord *main_thread = &vm->thread_state->main_thread;
    if (!main_thread->exited_via_thrd_exit)
        return;
    main_thread->exited_via_thrd_exit = 0;
    for (int pass = 0; pass < CCCC_TSS_DTOR_ITERATIONS; pass++) {
        int ran_any = 0;
        for (TssValue *value = main_thread->values; value;
             value                   = value->next) {
            if (!value->value)
                continue;
            TssKey *keyrec = find_key(vm, value->key);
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
    bool entered = cccc_main_enter(vm);
    cc_race_release(vm, main_thread);
    thread_ended(vm, main_thread);
    while (!vm->run_faulted && program_thread_live(vm))
        wait_thread_end(vm);
    cc_race_settle(vm);
    main_thread->exited = main_thread->joined = main_thread->detached = 0;
    cccc_main_leave(vm, entered);
}

static void yield_gil(VirtualMachine *vm) {
    GilPause pause;
    save_and_release_gil(vm, &pause);
    cccc_gil_let_waiter_in(pause.gil, pause.gil_takes);
    acquire_and_restore_gil(vm, &pause);
}

void cccc_thrd_let_main_in(VirtualMachine *vm) {
    if (cccc_gil_wanted(vm))
        yield_gil(vm);
}

// A thread holding the GIL never gives it up by itself, so a plain
// sched_yield would leave a spinning thread's partner unscheduled.
static long long wrap_thrd_yield(void) {
    VirtualMachine *vm = current_vm();
    if (vm)
        yield_gil(vm);
    else
        sched_yield();
    return 0;
}

static long long wrap_thrd_sleep(long long durp, long long remp) {
    if (!durp)
        return -1;
    VirtualMachine *vm = current_vm();
    GilPause        caller_state;
    if (vm && end_if_cancelled(vm))
        return 0;
    if (vm)
        save_and_release_gil(vm, &caller_state);
    int rc = (vm && vm->cancel_used ? cancellable_nanosleep : nanosleep)(
        (const struct timespec *)durp, (struct timespec *)remp);
    if (vm) {
        acquire_and_restore_gil(vm, &caller_state);
        end_if_cancelled(vm);
    }
    return rc == 0 ? 0 : (errno == EINTR ? -1 : -2);
}

static pthread_mutex_t *ensure_mtx(GuestMtx *mtx) {
    if (!mtx)
        return NULL;
    if (mtx->handle)
        return (pthread_mutex_t *)mtx->handle;
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    if (mtx->type & MTX_RECURSIVE)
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
    mtx->handle = host;
    mtx->state  = 1;
    return host;
}

// A mtx_t from automatic storage holds garbage, so init never reads the handle.
static long long wrap_mtx_init(long long mtxp, long long type) {
    GuestMtx *mtx = (GuestMtx *)mtxp;
    if (!mtx || type < 0 || type > (MTX_RECURSIVE | MTX_TIMED))
        return THRD_ERROR;
    mtx->handle = NULL;
    mtx->type   = (int)type;
    return ensure_mtx(mtx) ? THRD_SUCCESS : THRD_ERROR;
}

static void note_locked(VirtualMachine *vm, void *mutex) {
    cc_race_acquire(vm, mutex);
    if (!(vm->flags & CCCC_THREAD_SAFETY))
        return;
    ThreadRecord *tr = current_thread(vm);
    if (tr)
        thread_add_held_lock(tr, mutex);
}

static void note_unlocked(VirtualMachine *vm, void *mutex) {
    if (!(vm->flags & CCCC_THREAD_SAFETY))
        return;
    cc_race_release(vm, mutex);
    ThreadRecord *tr = current_thread(vm);
    if (tr)
        thread_remove_held_lock(tr, mutex);
}

// The cores below return 0 or an errno value. `key` is the lock's address in
// the guest, which -fthread-safety knows it by.

static int lock_mutex(VirtualMachine *vm, void *key, pthread_mutex_t *host) {
    if (vm->flags & CCCC_THREAD_SAFETY) {
        ThreadRecord *tr = current_thread(vm);
        if (tr && holds_lock(tr, key)) {
            // The host gives the owner only a recursive mutex.
            if (pthread_mutex_trylock(host) != 0) {
                report_double_lock(tr, key);
                return EDEADLK;
            }
            note_locked(vm, key);
            return 0;
        }
        if (tr)
            check_lock_order(vm, tr, key);
    }
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_mutex_lock(host);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == 0)
        note_locked(vm, key);
    return rc;
}

static int trylock_mutex(VirtualMachine *vm, void *key,
                         pthread_mutex_t *host) {
    int rc = pthread_mutex_trylock(host);
    if (rc == 0)
        note_locked(vm, key);
    return rc;
}

static int timedlock_mutex(VirtualMachine *vm, void *key,
                           pthread_mutex_t       *host,
                           const struct timespec *deadline) {
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc;
#if defined(__linux__)
    rc = pthread_mutex_timedlock(host, deadline);
#else
    // macOS has no pthread_mutex_timedlock: poll every millisecond.
    for (;;) {
        rc = pthread_mutex_trylock(host);
        if (rc == 0)
            break;
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec > deadline->tv_sec ||
            (now.tv_sec == deadline->tv_sec &&
             now.tv_nsec >= deadline->tv_nsec)) {
            rc = ETIMEDOUT;
            break;
        }
        struct timespec delay = {0, 1000000};
        nanosleep(&delay, NULL);
    }
#endif
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == 0)
        note_locked(vm, key);
    return rc;
}

static int unlock_mutex(VirtualMachine *vm, void *key, pthread_mutex_t *host) {
    int rc = pthread_mutex_unlock(host);
    if (rc == 0)
        note_unlocked(vm, key);
    return rc;
}

static clockid_t cond_clock(const pthread_cond_t *cond) {
#ifdef __GLIBC__
    // __condvar_get_private's flags word holds the clock in bit 1.
    if (__atomic_load_n(&cond->__data.__wrefs, __ATOMIC_RELAXED) & 2)
        return CLOCK_MONOTONIC;
#else
    (void)cond;
#endif
    return CLOCK_REALTIME;
}

// A cancellation point, before and after the wait. In a program that uses
// pthread_cancel a wait lasts one slice at most, and EAGAIN says it ran out.
static int wait_cond_slice(VirtualMachine *vm, pthread_cond_t *cond, void *key,
                           pthread_mutex_t *host,
                           const struct timespec *deadline) {
    if (end_if_cancelled(vm))
        return 0;
    struct timespec slice;
    bool            sliced = false;
    if (vm->cancel_used) {
        clock_gettime(cond_clock(cond), &slice);
        slice.tv_nsec += CANCEL_SLICE_NS;
        if (slice.tv_nsec >= 1000000000L) {
            slice.tv_nsec -= 1000000000L;
            slice.tv_sec++;
        }
        sliced = !deadline || timespec_less(&slice, deadline);
        if (sliced)
            deadline = &slice;
    }
    cc_race_release(vm, key);
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = deadline ? pthread_cond_timedwait(cond, host, deadline)
                      : pthread_cond_wait(cond, host);
    acquire_and_restore_gil(vm, &caller_state);
    cc_race_acquire(vm, key);
    if (end_if_cancelled(vm))
        return 0;
    return sliced && rc == ETIMEDOUT ? EAGAIN : rc;
}

// The end of a slice looks like a wakeup for no reason, which the caller has to
// allow for. Waiting on here could miss a signal sent between two slices.
static int wait_cond(VirtualMachine *vm, pthread_cond_t *cond, void *key,
                     pthread_mutex_t *host, const struct timespec *deadline) {
    int rc = wait_cond_slice(vm, cond, key, host, deadline);
    return rc == EAGAIN ? 0 : rc;
}

static int thrd_status(int rc) {
    switch (rc) {
    case 0:         return THRD_SUCCESS;
    case EBUSY:     return THRD_BUSY;
    case ETIMEDOUT: return THRD_TIMEDOUT;
    default:        return THRD_ERROR;
    }
}

static long long wrap_mtx_lock(long long mtxp) {
    VirtualMachine  *vm   = current_vm();
    pthread_mutex_t *host = ensure_mtx((GuestMtx *)mtxp);
    return vm && host ? thrd_status(lock_mutex(vm, (void *)mtxp, host))
                      : THRD_ERROR;
}

static long long wrap_mtx_trylock(long long mtxp) {
    VirtualMachine  *vm   = current_vm();
    pthread_mutex_t *host = ensure_mtx((GuestMtx *)mtxp);
    return vm && host ? thrd_status(trylock_mutex(vm, (void *)mtxp, host))
                      : THRD_ERROR;
}

static long long wrap_mtx_timedlock(long long mtxp, long long tsp) {
    VirtualMachine  *vm   = current_vm();
    GuestMtx        *mtx  = (GuestMtx *)mtxp;
    pthread_mutex_t *host = ensure_mtx(mtx);
    if (!vm || !host || !tsp || !(mtx->type & MTX_TIMED))
        return THRD_ERROR;
    return thrd_status(
        timedlock_mutex(vm, mtx, host, (const struct timespec *)tsp));
}

static long long wrap_mtx_unlock(long long mtxp) {
    VirtualMachine *vm  = current_vm();
    GuestMtx       *mtx = (GuestMtx *)mtxp;
    if (!vm || !mtx || !mtx->handle)
        return THRD_ERROR;
    return thrd_status(unlock_mutex(vm, mtx, (pthread_mutex_t *)mtx->handle));
}

static void forget_lock(VirtualMachine *vm, void *key, size_t size) {
    lock_graph_forget(vm, key);
    cc_race_forget(vm, key, size);
}

static long long wrap_mtx_destroy(long long mtxp) {
    VirtualMachine *vm  = current_vm();
    GuestMtx       *mtx = (GuestMtx *)mtxp;
    if (!vm || !mtx || !mtx->handle)
        return 0;
    pthread_mutex_destroy((pthread_mutex_t *)mtx->handle);
    sync_handle_free(vm, mtx->handle);
    forget_lock(vm, mtx, sizeof(*mtx));
    mtx->handle = NULL;
    mtx->state  = 0;
    return 0;
}

static long long cnd_wait_until(long long condp, long long mtxp,
                                const struct timespec *deadline) {
    VirtualMachine  *vm    = current_vm();
    pthread_cond_t  *cond  = ensure_cond((GuestCnd *)condp);
    pthread_mutex_t *mutex = ensure_mtx((GuestMtx *)mtxp);
    if (!vm || !cond || !mutex)
        return THRD_ERROR;
    return thrd_status(wait_cond(vm, cond, (void *)mtxp, mutex, deadline));
}

static long long wrap_cnd_wait(long long condp, long long mtxp) {
    return cnd_wait_until(condp, mtxp, NULL);
}

static long long wrap_cnd_timedwait(long long condp, long long mtxp,
                                    long long tsp) {
    return tsp ? cnd_wait_until(condp, mtxp, (const struct timespec *)tsp)
               : THRD_ERROR;
}

// The flag is 0 (not run), 1 (running) or 2 (done); a caller that loses the
// race waits for 2. `func` is a guest function pointer, so it runs through
// cccc_call_guest_callback, as this native is itself a nested call.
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
        cc_race_release(vm, flag);
        __atomic_store_n(flag, 2, __ATOMIC_RELEASE);
        return 0;
    }
    while (__atomic_load_n(flag, __ATOMIC_ACQUIRE) != 2 &&
           !cccc_thrd_should_abandon(vm))
        yield_gil(vm);
    cc_race_acquire(vm, flag);
    return 0;
}

// ---- <pthread.h> natives ----
//
// They work on the host's own objects in guest memory, so a lock can be shared
// with a C library, and return errno values.

// A thread's interpreter runs on its host stack, so a stack is never smaller
// than the default, nor memory the guest picked. The rest is as asked.
static int host_attr_init(pthread_attr_t *host, const pthread_attr_t *guest) {
    int rc = pthread_attr_init(host);
    if (rc != 0)
        return rc;
    int                value;
    size_t             size, own_size;
    struct sched_param param;
    pthread_attr_getdetachstate(guest, &value);
    pthread_attr_setdetachstate(host, value);
    pthread_attr_getguardsize(guest, &size);
    pthread_attr_setguardsize(host, size);
    pthread_attr_getstacksize(guest, &size);
    pthread_attr_getstacksize(host, &own_size);
    if (size > own_size)
        pthread_attr_setstacksize(host, size);
    pthread_attr_getscope(guest, &value);
    pthread_attr_setscope(host, value);
    pthread_attr_getinheritsched(guest, &value);
    pthread_attr_setinheritsched(host, value);
    pthread_attr_getschedpolicy(guest, &value);
    pthread_attr_setschedpolicy(host, value);
    pthread_attr_getschedparam(guest, &param);
    pthread_attr_setschedparam(host, &param);
    return 0;
}

static long long wrap_pthread_create(long long threadp, long long attrp,
                                     long long func, long long arg) {
    VirtualMachine *vm = current_vm();
    if (!vm || !threadp)
        return EINVAL;
    pthread_attr_t attr;
    if (attrp) {
        int rc = host_attr_init(&attr, (const pthread_attr_t *)attrp);
        if (rc != 0)
            return rc;
    }
    int rc = create_thread(vm, func, arg, attrp ? &attr : NULL, NULL,
                           (pthread_t *)threadp);
    if (attrp)
        pthread_attr_destroy(&attr);
    return rc;
}

static long long wrap_pthread_join(long long thr, long long resp) {
    VirtualMachine *vm = current_vm();
    if (!vm)
        return EINVAL;
    if (end_if_cancelled(vm))
        return 0;
    ThreadRecord *rec = find_pthread(vm, (pthread_t)thr);
    long long     result;
    int           rc;
    if (rec) {
        rc = join_thread(vm, rec, &result);
    } else {
        void    *host_result;
        GilPause caller_state;
        save_and_release_gil(vm, &caller_state);
        rc = pthread_join((pthread_t)thr, &host_result);
        acquire_and_restore_gil(vm, &caller_state);
        cc_race_acquire(vm, NULL);
        result = (long long)host_result;
    }
    if (rc == 0 && resp)
        *(void **)resp = (void *)result;
    return rc;
}

static long long wrap_pthread_detach(long long thr) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = vm ? find_pthread(vm, (pthread_t)thr) : NULL;
    return rec ? detach_thread(vm, rec) : pthread_detach((pthread_t)thr);
}

static long long wrap_pthread_exit(long long result) {
    VirtualMachine *vm = current_vm();
    if (vm)
        exit_thread(vm, result);
    return 0;
}

// A library's thread that is in a callback leaves it at a cancellation point,
// and the host ends the thread after that.
static long long wrap_pthread_cancel(long long thr) {
    VirtualMachine *vm     = current_vm();
    pthread_t       thread = (pthread_t)thr;
    if (!vm)
        return pthread_cancel(thread);
    ThreadRecord *rec = find_pthread(vm, thread);
    int           rc  = 0;
    if (!rec) {
        pthread_mutex_lock(&adopted_lock);
        for (rec = vm->adopted_threads; rec; rec = rec->adopted_next)
            if (rec->in_callback && pthread_equal(rec->host_thread, thread))
                break;
        pthread_mutex_unlock(&adopted_lock);
        rc = pthread_cancel(thread);
    }
    if (rec && rc == 0) {
        cc_race_release(vm, &rec->cancelled);
        __atomic_store_n(&rec->cancelled, true, __ATOMIC_RELEASE);
    }
    return rc;
}

static long long wrap_pthread_testcancel(void) {
    VirtualMachine *vm = current_vm();
    // A loop that only tests lets the thread that would cancel it run.
    if (vm && !end_if_cancelled(vm)) {
        yield_gil(vm);
        end_if_cancelled(vm);
    }
    return 0;
}

static int swap_setting(int *setting, int value, int a, int b, int *old) {
    if (value != a && value != b)
        return EINVAL;
    if (old)
        *old = *setting;
    *setting = value;
    return 0;
}

static long long wrap_pthread_setcancelstate(long long state, long long old) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = vm ? current_thread(vm) : NULL;
    return rec ? swap_setting(&rec->cancel_state, (int)state,
                              PTHREAD_CANCEL_ENABLE, PTHREAD_CANCEL_DISABLE,
                              (int *)old)
               : EINVAL;
}

// Either type waits for a cancellation point.
static long long wrap_pthread_setcanceltype(long long type, long long old) {
    VirtualMachine *vm  = current_vm();
    ThreadRecord   *rec = vm ? current_thread(vm) : NULL;
    return rec ? swap_setting(&rec->cancel_type, (int)type,
                              PTHREAD_CANCEL_DEFERRED,
                              PTHREAD_CANCEL_ASYNCHRONOUS, (int *)old)
               : EINVAL;
}

static long long wrap___cccc_cleanup_push(long long routine, long long arg) {
    VirtualMachine *vm      = current_vm();
    ThreadRecord   *rec     = vm ? current_thread(vm) : NULL;
    CleanupHandler *handler = rec ? malloc(sizeof *handler) : NULL;
    if (handler) {
        *handler      = (CleanupHandler){routine, (void *)arg, rec->cleanups};
        rec->cleanups = handler;
    }
    return 0;
}

static long long wrap___cccc_cleanup_pop(long long execute) {
    VirtualMachine *vm      = current_vm();
    ThreadRecord   *rec     = vm ? current_thread(vm) : NULL;
    CleanupHandler *handler = rec ? rec->cleanups : NULL;
    if (!handler)
        return 0;
    rec->cleanups     = handler->next;
    long long routine = handler->routine, arg = (long long)handler->arg, ignored;
    free(handler);
    if ((int)execute)
        cccc_call_guest_callback(vm, routine, &arg, 1, &ignored);
    return 0;
}

static long long wrap_pthread_self(void) {
    return (long long)pthread_self();
}

static long long wrap_pthread_equal(long long a, long long b) {
    return pthread_equal((pthread_t)a, (pthread_t)b);
}

static long long wrap_pthread_mutex_lock(long long m) {
    VirtualMachine *vm = current_vm();
    return vm ? lock_mutex(vm, (void *)m, (pthread_mutex_t *)m) : EINVAL;
}

static long long wrap_pthread_mutex_trylock(long long m) {
    VirtualMachine *vm = current_vm();
    return vm ? trylock_mutex(vm, (void *)m, (pthread_mutex_t *)m) : EINVAL;
}

static long long wrap_pthread_mutex_unlock(long long m) {
    VirtualMachine *vm = current_vm();
    return vm ? unlock_mutex(vm, (void *)m, (pthread_mutex_t *)m) : EINVAL;
}

static long long wrap_pthread_mutex_destroy(long long m) {
    VirtualMachine *vm = current_vm();
    int             rc = pthread_mutex_destroy((pthread_mutex_t *)m);
    if (rc == 0 && vm)
        forget_lock(vm, (void *)m, sizeof(pthread_mutex_t));
    return rc;
}

static long long wrap_pthread_cond_wait(long long cond, long long m) {
    VirtualMachine *vm = current_vm();
    return vm ? wait_cond(vm, (pthread_cond_t *)cond, (void *)m,
                          (pthread_mutex_t *)m, NULL)
              : EINVAL;
}

static long long wrap_pthread_cond_timedwait(long long cond, long long m,
                                             long long deadline) {
    VirtualMachine *vm = current_vm();
    return vm && deadline
               ? wait_cond(vm, (pthread_cond_t *)cond, (void *)m,
                           (pthread_mutex_t *)m,
                           (const struct timespec *)deadline)
               : EINVAL;
}

// Readers and writers pass on two clocks, so that readers do not order each
// other. A writer is known by the lock's address, the readers by the next byte.
static void *readers_of(void *lock) {
    return (char *)lock + 1;
}

static void note_rwlocked(VirtualMachine *vm, void *lock, bool write) {
    if (!(vm->flags & CCCC_THREAD_SAFETY))
        return;
    cc_race_acquire(vm, lock);
    if (!write)
        return;
    cc_race_acquire(vm, readers_of(lock));
    ThreadRecord *tr = current_thread(vm);
    if (tr)
        thread_add_held_lock(tr, lock);
}

typedef int (*RwlockFn)(pthread_rwlock_t *);

static int lock_rwlock(void *lock, bool write, RwlockFn fn) {
    VirtualMachine *vm = current_vm();
    if (!vm)
        return EINVAL;
    ThreadRecord *tr =
        vm->flags & CCCC_THREAD_SAFETY ? current_thread(vm) : NULL;
    if (tr && write && !holds_lock(tr, lock))
        check_lock_order(vm, tr, lock);
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = fn(lock);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == 0)
        note_rwlocked(vm, lock, write);
    return rc;
}

static int trylock_rwlock(void *lock, bool write, RwlockFn fn) {
    VirtualMachine *vm = current_vm();
    int             rc = fn(lock);
    if (rc == 0 && vm)
        note_rwlocked(vm, lock, write);
    return rc;
}

static long long wrap_pthread_rwlock_rdlock(long long lock) {
    return lock_rwlock((void *)lock, false, pthread_rwlock_rdlock);
}

static long long wrap_pthread_rwlock_wrlock(long long lock) {
    return lock_rwlock((void *)lock, true, pthread_rwlock_wrlock);
}

static long long wrap_pthread_rwlock_tryrdlock(long long lock) {
    return trylock_rwlock((void *)lock, false, pthread_rwlock_tryrdlock);
}

static long long wrap_pthread_rwlock_trywrlock(long long lock) {
    return trylock_rwlock((void *)lock, true, pthread_rwlock_trywrlock);
}

static long long wrap_pthread_rwlock_unlock(long long lock) {
    VirtualMachine *vm = current_vm();
    int             rc = pthread_rwlock_unlock((pthread_rwlock_t *)lock);
    if (rc != 0 || !vm || !(vm->flags & CCCC_THREAD_SAFETY))
        return rc;
    ThreadRecord *tr = current_thread(vm);
    if (tr && holds_lock(tr, (void *)lock))
        note_unlocked(vm, (void *)lock);
    else
        cc_race_release(vm, readers_of((void *)lock));
    return 0;
}

static long long wrap_pthread_rwlock_destroy(long long lock) {
    VirtualMachine *vm = current_vm();
    int             rc = pthread_rwlock_destroy((pthread_rwlock_t *)lock);
    if (rc == 0 && vm)
        forget_lock(vm, (void *)lock, sizeof(pthread_rwlock_t));
    return rc;
}

// The guest function a pthread_once on this thread is to call. The host makes
// the other callers wait, so the GIL is free meanwhile.
typedef struct {
    VirtualMachine *vm;
    long long       func;
    const void     *flag;
    GilPause        pause;
} OnceCall;
static _Thread_local OnceCall *t_once;

static void run_once(void) {
    OnceCall *call = t_once;
    acquire_and_restore_gil(call->vm, &call->pause);
    long long ignored;
    cccc_call_guest_callback(call->vm, call->func, NULL, 0, &ignored);
    cc_race_release(call->vm, call->flag);
    save_and_release_gil(call->vm, &call->pause);
}

static long long wrap_pthread_once(long long flag, long long func) {
    VirtualMachine *vm = current_vm();
    if (!vm || !flag || !func)
        return EINVAL;
    OnceCall  call  = {.vm = vm, .func = func, .flag = (void *)flag};
    OnceCall *outer = t_once;
    t_once          = &call;
    save_and_release_gil(vm, &call.pause);
    int rc = pthread_once((pthread_once_t *)flag, run_once);
    acquire_and_restore_gil(vm, &call.pause);
    t_once = outer;
    cc_race_acquire(vm, (void *)flag);
    return rc;
}

// Keys are the VM's own, as its threads run the destructors.
static long long wrap_pthread_key_create(long long keyp, long long dtor) {
    unsigned int key;
    long long    status = wrap_tss_create((long long)&key, dtor);
    if (!keyp || status != THRD_SUCCESS)
        return status == THRD_NOMEM ? ENOMEM : EINVAL;
    *(pthread_key_t *)keyp = key;
    return 0;
}

static long long wrap_pthread_key_delete(long long key) {
    VirtualMachine *vm  = current_vm();
    TssKey         *rec = vm ? find_key(vm, (int)key) : NULL;
    if (!rec || rec->deleted)
        return EINVAL;
    rec->deleted = 1;
    return 0;
}

static long long wrap_pthread_setspecific(long long key, long long value) {
    long long status = wrap_tss_set(key, value);
    return status == THRD_SUCCESS ? 0 : status == THRD_NOMEM ? ENOMEM : EINVAL;
}

static long long wrap_sched_yield(void) {
    return wrap_thrd_yield();
}

#if defined(__linux__)
static long long wrap_pthread_mutex_timedlock(long long m, long long deadline) {
    VirtualMachine *vm = current_vm();
    return vm && deadline
               ? timedlock_mutex(vm, (void *)m, (pthread_mutex_t *)m,
                                 (const struct timespec *)deadline)
               : EINVAL;
}

static int timedlock_rwlock(void *lock, const struct timespec *deadline,
                            bool write) {
    VirtualMachine *vm = current_vm();
    if (!vm || !deadline)
        return EINVAL;
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = write ? pthread_rwlock_timedwrlock(lock, deadline)
                   : pthread_rwlock_timedrdlock(lock, deadline);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == 0)
        note_rwlocked(vm, lock, write);
    return rc;
}

static long long wrap_pthread_rwlock_timedrdlock(long long lock,
                                                 long long deadline) {
    return timedlock_rwlock((void *)lock, (const struct timespec *)deadline,
                            false);
}

static long long wrap_pthread_rwlock_timedwrlock(long long lock,
                                                 long long deadline) {
    return timedlock_rwlock((void *)lock, (const struct timespec *)deadline,
                            true);
}

static long long wrap_pthread_barrier_wait(long long barrier) {
    VirtualMachine *vm = current_vm();
    if (!vm)
        return EINVAL;
    cc_race_release(vm, (void *)barrier);
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_barrier_wait((pthread_barrier_t *)barrier);
    acquire_and_restore_gil(vm, &caller_state);
    cc_race_acquire(vm, (void *)barrier);
    return rc;
}

static long long wrap_pthread_barrier_destroy(long long barrier) {
    VirtualMachine *vm = current_vm();
    int             rc = pthread_barrier_destroy((pthread_barrier_t *)barrier);
    if (rc == 0 && vm)
        cc_race_forget(vm, (void *)barrier, sizeof(pthread_barrier_t));
    return rc;
}

static long long wrap_pthread_spin_lock(long long lock) {
    VirtualMachine *vm = current_vm();
    if (!vm)
        return EINVAL;
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_spin_lock((pthread_spinlock_t *)lock);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == 0)
        cc_race_acquire(vm, (void *)lock);
    return rc;
}

static long long wrap_pthread_spin_trylock(long long lock) {
    VirtualMachine *vm = current_vm();
    int             rc = pthread_spin_trylock((pthread_spinlock_t *)lock);
    if (rc == 0 && vm)
        cc_race_acquire(vm, (void *)lock);
    return rc;
}

static long long wrap_pthread_spin_unlock(long long lock) {
    VirtualMachine *vm = current_vm();
    if (vm)
        cc_race_release(vm, (void *)lock);
    return pthread_spin_unlock((pthread_spinlock_t *)lock);
}
#else
static long long wrap_pthread_cond_timedwait_relative_np(long long cond,
                                                         long long m,
                                                         long long wait) {
    VirtualMachine *vm = current_vm();
    if (!vm || !wait)
        return EINVAL;
    const struct timespec *rel = (const struct timespec *)wait;
    struct timespec        until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec  += rel->tv_sec;
    until.tv_nsec += rel->tv_nsec;
    if (until.tv_nsec >= 1000000000) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000;
    }
    // The caller's next wait would start from the beginning, so go on here. A
    // signal missed between two slices costs no more than the time asked for.
    int rc;
    do
        rc = wait_cond_slice(vm, (pthread_cond_t *)cond, (void *)m,
                             (pthread_mutex_t *)m, &until);
    while (rc == EAGAIN);
    return rc;
}
#endif

// Calls that neither block nor order anything go to the host as they are.
#define HOST1(name, A)                                                         \
    static long long wrap_##name(long long a) {                                \
        return name((A)a);                                                     \
    }
#define HOST2(name, A, B)                                                      \
    static long long wrap_##name(long long a, long long b) {                   \
        return name((A)a, (B)b);                                               \
    }
#define HOST3(name, A, B, C)                                                   \
    static long long wrap_##name(long long a, long long b, long long c) {      \
        return name((A)a, (B)b, (C)c);                                         \
    }
typedef struct sched_param SchedParam;
#include "pthread_host_calls.inc"
#undef HOST1
#undef HOST2
#undef HOST3

static void register_pthread_functions(VirtualMachine *vm) {
#define WRAPPED(name, nargs)                                                   \
    cc_register_cfunc(vm, #name, (void *)wrap_##name, nargs, 0);
#define HOST1(name, A)       WRAPPED(name, 1)
#define HOST2(name, A, B)    WRAPPED(name, 2)
#define HOST3(name, A, B, C) WRAPPED(name, 3)
#include "pthread_host_calls.inc"
#undef HOST1
#undef HOST2
#undef HOST3
    WRAPPED(pthread_create, 4)
    WRAPPED(pthread_join, 2)
    WRAPPED(pthread_detach, 1)
    WRAPPED(pthread_exit, 1)
    WRAPPED(pthread_self, 0)
    WRAPPED(pthread_cancel, 1)
    WRAPPED(pthread_testcancel, 0)
    WRAPPED(pthread_setcancelstate, 2)
    WRAPPED(pthread_setcanceltype, 2)
    WRAPPED(__cccc_cleanup_push, 2)
    WRAPPED(__cccc_cleanup_pop, 1)
    WRAPPED(pthread_equal, 2)
    WRAPPED(pthread_mutex_lock, 1)
    WRAPPED(pthread_mutex_trylock, 1)
    WRAPPED(pthread_mutex_unlock, 1)
    WRAPPED(pthread_mutex_destroy, 1)
    WRAPPED(pthread_cond_wait, 2)
    WRAPPED(pthread_cond_timedwait, 3)
    WRAPPED(pthread_rwlock_rdlock, 1)
    WRAPPED(pthread_rwlock_wrlock, 1)
    WRAPPED(pthread_rwlock_tryrdlock, 1)
    WRAPPED(pthread_rwlock_trywrlock, 1)
    WRAPPED(pthread_rwlock_unlock, 1)
    WRAPPED(pthread_rwlock_destroy, 1)
    WRAPPED(pthread_once, 2)
    WRAPPED(pthread_key_create, 2)
    WRAPPED(pthread_key_delete, 1)
    WRAPPED(pthread_setspecific, 2)
    cc_register_cfunc(vm, "pthread_getspecific", (void *)wrap_tss_get, 1, 0);
    WRAPPED(sched_yield, 0)
#if defined(__linux__)
    WRAPPED(pthread_mutex_timedlock, 2)
    WRAPPED(pthread_rwlock_timedrdlock, 2)
    WRAPPED(pthread_rwlock_timedwrlock, 2)
    WRAPPED(pthread_barrier_wait, 1)
    WRAPPED(pthread_barrier_destroy, 1)
    WRAPPED(pthread_spin_lock, 1)
    WRAPPED(pthread_spin_trylock, 1)
    WRAPPED(pthread_spin_unlock, 1)
#else
    WRAPPED(pthread_cond_timedwait_relative_np, 3)
#endif
#undef WRAPPED
}

void register_threads_functions(VirtualMachine *vm) {
    register_pthread_functions(vm);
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
    // include/threads.h renames call_once to this.
    cc_register_cfunc(vm, "__cccc_call_once", (void *)wrap_call_once, 2, 0);
}

// Marks the guest threads created during test `epoch` abandoned, then gives
// them up to grace_ms to end and reaps the ones that did. Returns how many
// are still blocked; those stay flagged and exit as soon as they wake. Call
// with the GIL held once.
int cccc_thrd_reap_abandoned(VirtualMachine *vm, unsigned epoch,
                                int grace_ms, int *stopped) {
    if (!vm || !epoch)
        return 0;
    cccc_thrd_main_reclaim(vm);
    int blocked = 0;
    for (int waited = 0;; waited++) {
        blocked = 0;
        for (ThreadRecord *rec = vm->test_threads; rec; rec = rec->test_next) {
            if (rec->epoch != epoch)
                continue;
            if (!rec->exited)
                mark_abandoned(vm, rec);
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
    if (stopped)
        *stopped = vm->threads_abandoned;
    vm->threads_abandoned = 0;
    return blocked;
}

static bool ended_comptime_running(VirtualMachine *vm, ThreadRecord *main) {
    for (ThreadRecord *t = vm->thread_records; t; t = t->next)
        if (t != main && t->comptime_ended && !t->exited)
            return true;
    return false;
}

void cccc_thrd_cleanup(VirtualMachine *vm) {
    if (!vm)
        return;
    vm->test_threads = NULL;
    ThreadRecord *main_thread =
        vm->thread_state ? &vm->thread_state->main_thread : NULL;
    bool entered = vm->gil_initialized && !cccc_gil_held(vm);
    if (entered)
        cccc_gil_acquire_for_host(vm);
    // A thread whose comptime call ended stops when it next takes the GIL.
    for (int waited = 0; entered && waited < CCCC_ENDED_GRACE_MS &&
                         ended_comptime_running(vm, main_thread);
         waited++) {
        cccc_gil_release(vm);
        usleep(1000);
        cccc_gil_acquire(vm);
    }
    // Before the records go: the VM may still hold a thread's stack.
    cccc_thrd_main_reclaim(vm);
    free(vm->main_snapshot);
    vm->main_snapshot = NULL;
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
    vm->threads_outlive = live_threads;
    if (live_threads)
        cccc_gil_abandon(vm);
    else if (entered)
        cccc_gil_release(vm);
    if (main_thread) {
        TssValue *value = main_thread->values;
        while (value) {
            TssValue *next = value->next;
            free(value);
            value = next;
        }
        main_thread->values = NULL;
        forget_cancellation(main_thread);
        // The main thread's ThreadRecord is embedded in ThreadState (not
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

    TssKey *key = vm->tss_keys;
    while (key) {
        TssKey *next = key->next;
        free(key);
        key = next;
    }
    vm->tss_keys = NULL;

    free(vm->thread_state);
    vm->thread_state = NULL;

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

void cccc_thrd_cleanup(VirtualMachine *vm) {
    (void)vm;
}

void cccc_thrd_finish_main(VirtualMachine *vm) {
    (void)vm;
}
#endif
