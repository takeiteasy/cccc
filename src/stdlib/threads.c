// GIL-backed C11 threads for CCCC VM code, on host pthreads.
#include "cccc.h"
#include "bytecode.h"
#include "vm_runtime.h"
#include "host.h"
#include "race.h"

#if !defined(_WIN32) && !defined(_WIN64)
#include <errno.h>
#include <pthread.h>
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

struct ThreadRecord {
    pthread_t            host_thread;
    Gil                 *gil; // the VM may be gone before the thread starts
    VirtualMachine      *vm;
    ExecState            exec;
    long long            start_fn;
    void                *arg;
    int                  res; // the start function's return, or thrd_exit's code
    int                  vm_rc;
    int                  exited;
    int                  detached;
    int                  joined;
    TssValue            *values;
    struct ThreadRecord *next;
    // Lock-order tracking (-fthread-safety)
    void **held_locks; // the mtx_t addresses this thread holds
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

static ThreadState *thread_state(VirtualMachine *vm) {
    if (!vm->thread_state) {
        vm->thread_state = calloc(1, sizeof(ThreadState));
        if (!vm->thread_state)
            return NULL;
        vm->thread_state->main_thread.vm          = vm;
        vm->thread_state->main_thread.host_thread = pthread_self();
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

// Returns 1 if the lock attempt should be abandoned (a thread locking a
// non-recursive mutex it holds would block forever), 0 otherwise.
static int check_lock_safety(VirtualMachine *vm, ThreadRecord *tr,
                             void *mutex) {
    for (int i = 0; i < tr->held_locks_count; i++) {
        if (tr->held_locks[i] == mutex) {
            if (((GuestMtx *)mutex)->type & MTX_RECURSIVE)
                return 0;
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

    t_locals.self = rec;
    jmp_buf ended;
    t_ended_jmp = &ended;
    if (setjmp(ended) != 0)
        return end_comptime_thread(vm, rec);
    exit_if_orphaned();
    cccc_unwind_hold_begin();
    cccc_gil_take_held(vm, rec->gil);
    cccc_unwind_hold_end();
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
        rec->res = (int)vm->regs[REG_A0];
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
    cccc_gil_acquire(vm);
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
    cccc_gil_release(vm);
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

// The record behind a handle the guest passed. NULL for one never made here or
// already freed, and for main.
static ThreadRecord *find_thread(VirtualMachine *vm, long long handle) {
    for (ThreadRecord *rec = vm->thread_records; rec; rec = rec->next)
        if ((long long)rec == handle)
            return rec;
    return NULL;
}

static long long wrap_thrd_create(long long thrp, long long func,
                                  long long arg) {
    VirtualMachine *vm = current_vm();
    if (!vm || !thrp || !func)
        return THRD_ERROR;

    Pc entry = cc_guest_fn_entry(vm, func);
    if (entry == CCCC_INVALID_PC || entry > vm->text_ptr)
        return THRD_ERROR;

    ThreadRecord *rec = calloc(1, sizeof(*rec));
    if (!rec)
        return THRD_NOMEM;
    rec->vm       = vm;
    rec->gil      = vm->gil_mutex;
    rec->start_fn = func;
    rec->arg      = (void *)arg;
    // A thread's threads go with it: a hook's may start one during a test.
    const ThreadRecord *self = t_locals.self;
    rec->epoch = self && self->epoch ? self->epoch : vm->thread_epoch;
    if (cccc_exec_state_alloc_stack(vm, &rec->exec) != 0) {
        free(rec);
        return THRD_NOMEM;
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
            return THRD_NOMEM;
        }
        memcpy(rec->tls_seg, tmpl, rec->tls_size);
    }
    cccc_exec_state_prepare_call(vm, &rec->exec, entry, arg);
    if (rec->epoch) {
        rec->test_next   = vm->test_threads;
        vm->test_threads = rec;
    }
    link_thread(vm, rec);
    rec->race_slot = cc_race_thread_new(vm, false);

    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_create(&rec->host_thread, NULL, vm_thread_start, rec);
    acquire_and_restore_gil(vm, &caller_state);

    if (rc != 0) {
        unlink_thread(vm, rec);
        free_thread_record(rec);
        return rc == ENOMEM ? THRD_NOMEM : THRD_ERROR;
    }

    *(void **)thrp = rec;
    return THRD_SUCCESS;
}

// Main's host thread is not one to join: it goes on to end the program.
static bool join_main(VirtualMachine *vm) {
    ThreadRecord *rec = &vm->thread_state->main_thread;
    if (rec->joined || rec->detached || current_thread(vm) == rec)
        return false;
    rec->joined = 1;
    while (!rec->exited)
        wait_thread_end(vm);
    cc_race_acquire(vm, rec);
    return true;
}

static bool is_main_handle(VirtualMachine *vm, long long thr) {
    return vm->thread_state && thr == (long long)&vm->thread_state->main_thread;
}

static long long wrap_thrd_join(long long thr, long long resp) {
    VirtualMachine *vm  = current_vm();
    if (vm && is_main_handle(vm, thr)) {
        if (!join_main(vm))
            return THRD_ERROR;
        if (resp)
            *(int *)resp = vm->thread_state->main_thread.res;
        return THRD_SUCCESS;
    }
    ThreadRecord   *rec = vm ? find_thread(vm, thr) : NULL;
    if (!rec || rec->joined || rec->detached)
        return THRD_ERROR;

    // Claimed before the GIL goes: a second joiner is turned away.
    rec->joined = 1;
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_join(rec->host_thread, NULL);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc != 0) {
        rec->joined = 0;
        return THRD_ERROR;
    }
    cc_race_thread_join(vm, rec->race_slot);
    if (resp)
        *(int *)resp = rec->res;
    unlink_thread(vm, rec);
    free_thread_record(rec);
    return THRD_SUCCESS;
}

static long long wrap_thrd_detach(long long thr) {
    VirtualMachine *vm = current_vm();
    if (vm && is_main_handle(vm, thr)) {
        ThreadRecord *main_thread = &vm->thread_state->main_thread;
        if (main_thread->joined || main_thread->detached)
            return THRD_ERROR;
        main_thread->detached = 1;
        return THRD_SUCCESS;
    }
    ThreadRecord *rec = vm ? find_thread(vm, thr) : NULL;
    if (!rec || rec->joined || rec->detached ||
        pthread_detach(rec->host_thread) != 0)
        return THRD_ERROR;
    rec->detached = 1;
    if (rec->exited) {
        unlink_thread(vm, rec);
        free_thread_record(rec);
    }
    return THRD_SUCCESS;
}

static long long wrap_thrd_exit(long long code) {
    VirtualMachine *vm = current_vm();
    if (!vm)
        return 0;
    ThreadRecord *rec = current_thread(vm);
    if (rec) {
        rec->res                    = (int)code;
        rec->exited_via_thrd_exit = 1;
    }
    vm->regs[REG_A0] = code;
    vm->pc           = CCCC_INVALID_PC;
    cccc_thread_exit_begin();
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

// ---- C11 <threads.h> natives ----

#include <sched.h>

static void yield_gil(VirtualMachine *vm) {
    GilPause pause;
    save_and_release_gil(vm, &pause);
    cccc_gil_let_waiter_in(pause.gil, pause.gil_takes);
    acquire_and_restore_gil(vm, &pause);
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
    if (vm)
        save_and_release_gil(vm, &caller_state);
    int rc = nanosleep((const struct timespec *)durp,
                       remp ? (struct timespec *)remp : NULL);
    if (vm)
        acquire_and_restore_gil(vm, &caller_state);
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

static long long wrap_mtx_lock(long long mtxp) {
    VirtualMachine  *vm   = current_vm();
    pthread_mutex_t *host = ensure_mtx((GuestMtx *)mtxp);
    if (!vm || !host)
        return THRD_ERROR;
    if (vm->flags & CCCC_THREAD_SAFETY) {
        ThreadRecord *tr = current_thread(vm);
        if (tr && check_lock_safety(vm, tr, (void *)mtxp))
            return THRD_ERROR;
    }
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_mutex_lock(host);
    acquire_and_restore_gil(vm, &caller_state);
    if (rc != 0)
        return THRD_ERROR;
    note_locked(vm, (void *)mtxp);
    return THRD_SUCCESS;
}

static long long wrap_mtx_trylock(long long mtxp) {
    VirtualMachine  *vm   = current_vm();
    pthread_mutex_t *host = ensure_mtx((GuestMtx *)mtxp);
    if (!vm || !host)
        return THRD_ERROR;
    int rc = pthread_mutex_trylock(host);
    if (rc == EBUSY)
        return THRD_BUSY;
    if (rc != 0)
        return THRD_ERROR;
    note_locked(vm, (void *)mtxp);
    return THRD_SUCCESS;
}

static long long wrap_mtx_timedlock(long long mtxp, long long tsp) {
    VirtualMachine  *vm   = current_vm();
    GuestMtx        *mtx  = (GuestMtx *)mtxp;
    pthread_mutex_t *host = ensure_mtx(mtx);
    if (!vm || !host || !tsp || !(mtx->type & MTX_TIMED))
        return THRD_ERROR;
    const struct timespec *abs_ts = (const struct timespec *)tsp;
    GilPause               caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc;
#if defined(__linux__)
    rc = pthread_mutex_timedlock(host, abs_ts);
#else
    // macOS has no pthread_mutex_timedlock: poll every millisecond.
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
        struct timespec delay = {0, 1000000};
        nanosleep(&delay, NULL);
    }
#endif
    acquire_and_restore_gil(vm, &caller_state);
    if (rc == ETIMEDOUT)
        return THRD_TIMEDOUT;
    if (rc != 0)
        return THRD_ERROR;
    note_locked(vm, (void *)mtxp);
    return THRD_SUCCESS;
}

static long long wrap_mtx_unlock(long long mtxp) {
    VirtualMachine *vm  = current_vm();
    GuestMtx       *mtx = (GuestMtx *)mtxp;
    if (!mtx || !mtx->handle)
        return THRD_ERROR;
    if (pthread_mutex_unlock((pthread_mutex_t *)mtx->handle) != 0)
        return THRD_ERROR;
    if (vm && (vm->flags & CCCC_THREAD_SAFETY)) {
        cc_race_release(vm, mtx);
        ThreadRecord *tr = current_thread(vm);
        if (tr)
            thread_remove_held_lock(tr, (void *)mtxp);
    }
    return THRD_SUCCESS;
}

static long long wrap_mtx_destroy(long long mtxp) {
    VirtualMachine *vm  = current_vm();
    GuestMtx       *mtx = (GuestMtx *)mtxp;
    if (!vm || !mtx || !mtx->handle)
        return 0;
    pthread_mutex_destroy((pthread_mutex_t *)mtx->handle);
    sync_handle_free(vm, mtx->handle);
    lock_graph_forget(vm, mtx);
    cc_race_forget(vm, mtx, sizeof(*mtx));
    mtx->handle = NULL;
    mtx->state  = 0;
    return 0;
}

static long long wrap_cnd_wait(long long condp, long long mtxp) {
    VirtualMachine  *vm    = current_vm();
    pthread_cond_t  *cond  = ensure_cond((GuestCnd *)condp);
    pthread_mutex_t *mutex = ensure_mtx((GuestMtx *)mtxp);
    if (!vm || !cond || !mutex)
        return THRD_ERROR;
    cc_race_release(vm, (void *)mtxp);
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_cond_wait(cond, mutex);
    acquire_and_restore_gil(vm, &caller_state);
    cc_race_acquire(vm, (void *)mtxp);
    return rc == 0 ? THRD_SUCCESS : THRD_ERROR;
}

static long long wrap_cnd_timedwait(long long condp, long long mtxp,
                                    long long tsp) {
    VirtualMachine  *vm    = current_vm();
    pthread_cond_t  *cond  = ensure_cond((GuestCnd *)condp);
    pthread_mutex_t *mutex = ensure_mtx((GuestMtx *)mtxp);
    if (!vm || !cond || !mutex || !tsp)
        return THRD_ERROR;
    cc_race_release(vm, (void *)mtxp);
    GilPause caller_state;
    save_and_release_gil(vm, &caller_state);
    int rc = pthread_cond_timedwait(cond, mutex, (const struct timespec *)tsp);
    acquire_and_restore_gil(vm, &caller_state);
    cc_race_acquire(vm, (void *)mtxp);
    if (rc == ETIMEDOUT)
        return THRD_TIMEDOUT;
    return rc == 0 ? THRD_SUCCESS : THRD_ERROR;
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
        cccc_gil_acquire(vm);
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
