/* Host-fault recovery for the VM dispatch loop. */
#if !defined(_WIN32) && !defined(_WIN64)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "bytecode.h"
#include "vm_runtime.h"
#include "debug.h"
#include "host.h"
#include <pthread.h>
#include <sys/ucontext.h>

#if !defined(_WIN32) && !defined(_WIN64)

typedef struct HostSignalGuard HostSignalGuard;
struct HostSignalGuard {
    sigjmp_buf            env;
    VirtualMachine       *vm;
    HostSignalGuard      *previous;
    volatile sig_atomic_t signal;
    volatile sig_atomic_t guest_resume;
    void *volatile fault_addr;
    bool contained; // see DebuggerState.evaluating
    const char *volatile native; // native call the fault interrupted, or NULL
};

static const int host_fault_signals[] = {
    SIGSEGV,
#ifdef SIGBUS
    SIGBUS,
#endif
    SIGFPE,  SIGILL, SIGABRT,
};

#define HOST_FAULT_SIGNAL_COUNT                                                \
    ((int)(sizeof(host_fault_signals) / sizeof(host_fault_signals[0])))

static struct sigaction               saved_actions[HOST_FAULT_SIGNAL_COUNT];
static int                            host_handler_depth;
static _Thread_local HostSignalGuard *active_guard;
static _Thread_local sig_atomic_t     handlers_suspended;
_Thread_local CcNativeCall            cccc_native;

static int host_signal_index(int sig) {
    for (int i = 0; i < HOST_FAULT_SIGNAL_COUNT; i++)
        if (host_fault_signals[i] == sig)
            return i;
    return -1;
}

static void restore_and_raise_default(int sig, int idx) {
    sigaction(sig, &saved_actions[idx], NULL);
    raise(sig);
}

static void chain_saved_handler(int sig, siginfo_t *info, void *context) {
    int idx = host_signal_index(sig);
    if (idx < 0)
        return;

    struct sigaction *old = &saved_actions[idx];
    if (old->sa_handler == SIG_IGN)
        return;
    if (old->sa_handler == SIG_DFL) {
        restore_and_raise_default(sig, idx);
        return;
    }
    if (old->sa_flags & SA_SIGINFO)
        old->sa_sigaction(sig, info, context);
    else
        old->sa_handler(sig);
}

static void host_fault_handler(int sig, siginfo_t *info, void *context) {
    HostSignalGuard *guard = active_guard;
    if (!guard || handlers_suspended) {
        chain_saved_handler(sig, info, context);
        return;
    }

    SigSlot *slot = &guard->vm->vm_sigslots[sig];
    if (slot->action != 0 && !guard->contained) {
        _cccc_pending[sig] = 1;
        __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);

        /* Asynchronous signals can return to the interrupted instruction and
         * will be delivered at the next dispatch. A synchronous hardware
         * fault cannot return safely, so unwind and resume at the VM's next
         * bytecode PC, where the guest disposition is applied. */
        if (!info || info->si_code <= 0)
            return;
        guard->guest_resume = 1;
    }

    guard->signal     = sig;
    guard->fault_addr = info ? info->si_addr : NULL;
    guard->native     = cccc_native.name;

    /* Print the host C backtrace while the faulting stack is still live —
     * after siglongjmp it will be unwound and unavailable.  Only do this on
     * the fatal path (not when the guest is going to resume). */
    if (!guard->guest_resume && !guard->contained)
        cc_host_backtrace_print();

    siglongjmp(guard->env, 1);
}

// A fault inside a native call can leave a libc lock held, so the diagnostic
// uses write() and _exit() only: stdio, malloc and error_tok could hang.
typedef struct {
    char   buf[512];
    size_t len;
} FaultLine;

static void fault_put(FaultLine *l, const char *s) {
    for (; *s && l->len < sizeof l->buf - 1; s++)
        l->buf[l->len++] = *s;
}

static void fault_put_int(FaultLine *l, long v) {
    char tmp[24];
    int  n = 0;
    if (v < 0) {
        fault_put(l, "-");
        v = -v;
    }
    do
        tmp[n++] = (char)('0' + v % 10);
    while ((v /= 10) > 0);
    while (n > 0 && l->len < sizeof l->buf - 1)
        l->buf[l->len++] = tmp[--n];
}

static void fault_put_source(FaultLine *l, const char *file, int line) {
    fault_put(l, file);
    fault_put(l, ":");
    fault_put_int(l, line);
    fault_put(l, ": ");
}

static void fault_write(const FaultLine *l) {
    ssize_t ignored = write(STDERR_FILENO, l->buf, l->len);
    (void)ignored;
}

static void native_fault_exit(VirtualMachine *vm, int sig, const char *name) {
    FaultLine l   = {.len = 0};
    Token    *tok = vm->compiler.comptime.macro_call_tok;
    File     *file;
    int       line;
    // The comptime line that made the native call, else the call that began
    // the run. The source map lookup neither allocates nor takes a lock.
    if (vm->pc > 0 && cc_get_source_location(vm, vm->pc - 1, &file, &line, NULL) &&
        file && file->name)
        fault_put_source(&l, file->name, line);
    else if (tok && tok->file && tok->file->name)
        fault_put_source(&l, tok->file->name, tok->line_no);
    fault_put(&l, "error: compile-time execution terminated by host signal ");
    fault_put_int(&l, sig);
    fault_put(&l, " in '");
    fault_put(&l, name);
    fault_put(&l, "'\n");
    fault_write(&l);
    _exit(1);
}

static bool host_signal_debug_active(VirtualMachine *vm) {
    return vm && (vm->flags & CCCC_ENABLE_DEBUGGER) &&
           !(vm->flags & CCCC_NO_DEBUG_ON_CRASH) &&
           !vm->compiler.test.testing_mode && isatty(fileno(stdin)) &&
           isatty(fileno(stdout));
}

static bool install_host_handlers(HostSignalGuard *guard) {
    guard->previous = active_guard;

    if (host_handler_depth == 0) {
        struct sigaction action;
        memset(&action, 0, sizeof(action));
        sigemptyset(&action.sa_mask);
        action.sa_sigaction = host_fault_handler;
        action.sa_flags     = SA_SIGINFO;

        int installed       = 0;
        for (int i = 0; i < HOST_FAULT_SIGNAL_COUNT; i++) {
            int sig = host_fault_signals[i];
            if (sigaction(sig, NULL, &saved_actions[i]) != 0 ||
                sigaction(sig, &action, NULL) != 0) {
                for (int j = 0; j < installed; j++)
                    sigaction(host_fault_signals[j], &saved_actions[j], NULL);
                return false;
            }
            installed++;
        }
    }

    host_handler_depth++;
    active_guard = guard;
    return true;
}

static void uninstall_host_handlers(HostSignalGuard *guard) {
    active_guard = guard->previous;
    if (host_handler_depth <= 0)
        return;
    host_handler_depth--;
    if (host_handler_depth == 0) {
        for (int i = 0; i < HOST_FAULT_SIGNAL_COUNT; i++)
            sigaction(host_fault_signals[i], &saved_actions[i], NULL);
    }
}

static void make_guest_action(struct sigaction *sa, int action) {
    memset(sa, 0, sizeof(*sa));
    sigemptyset(&sa->sa_mask);
    sa->sa_handler = action == 1   ? SIG_IGN
                     : action == 2 ? _cccc_sig_shim
                                   : SIG_DFL;
}

// ---- Guest faults in a VM made with cc_new ----

typedef struct RunGuard RunGuard;
struct RunGuard {
    jmp_buf              *env; // the eval landing's
    VirtualMachine       *vm;
    RunGuard             *previous;
    volatile sig_atomic_t signal;
    void *volatile        addr;
    const char *volatile  library; // the function that crashed, or NULL
};

static const int run_fault_signals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL};
#define RUN_FAULT_SIGNAL_COUNT                                                 \
    ((int)(sizeof run_fault_signals / sizeof *run_fault_signals))

static struct sigaction host_actions[RUN_FAULT_SIGNAL_COUNT];
static bool             catching;
// A key, not a _Thread_local: the first use of one of those allocates, and
// this is read when a thread of the host crashes.
static pthread_key_t    run_guard_key;

static RunGuard *run_guard(void) {
    return catching ? pthread_getspecific(run_guard_key) : NULL;
}

static void run_guard_set(RunGuard *guard) {
    if (catching)
        pthread_setspecific(run_guard_key, guard);
}

static int run_signal_index(int sig) {
    for (int i = 0; i < RUN_FAULT_SIGNAL_COUNT; i++)
        if (run_fault_signals[i] == sig)
            return i;
    return -1;
}

// Whether kill, raise or the like sent the signal.
static bool was_sent(int sig, const siginfo_t *info, void *context) {
#if defined(__APPLE__) && defined(__aarch64__)
    // macOS fills in `info` as for a crash. What the processor last reported
    // tells, and the address if that was an earlier page fault.
    const ucontext_t *uc    = context;
    unsigned          class = uc->uc_mcontext->__es.__esr >> 26;
    if (sig == SIGSEGV || sig == SIGBUS)
        return class < 0x20 || class > 0x26 ||
               (class != 0x22 && class != 0x26 &&
                info->si_addr != (void *)uc->uc_mcontext->__es.__far);
    return class == 0x15 || (class >= 0x20 && class <= 0x26);
#else
    (void)sig, (void)context;
    return info->si_code <= 0 || info->si_code == SI_USER;
#endif
}

static void host_action(int sig, siginfo_t *info, void *context) {
    const struct sigaction *old = &host_actions[run_signal_index(sig)];
    if (old->sa_flags & SA_SIGINFO) {
        old->sa_sigaction(sig, info, context);
    } else if (old->sa_handler != SIG_DFL && old->sa_handler != SIG_IGN) {
        old->sa_handler(sig);
    } else if (!was_sent(sig, info, context)) {
        // It happens again on return, and then ends the process.
        signal(sig, SIG_DFL);
    } else if (old->sa_handler == SIG_DFL) {
        signal(sig, SIG_DFL);
        raise(sig);
    }
}

static void report_library_crash(VirtualMachine *vm, int sig) {
    FaultLine l = {.len = 0};
    File     *file;
    int       line;
    if (vm->pc > 0 &&
        cc_get_source_location(vm, vm->pc - 1, &file, &line, NULL) && file &&
        file->name)
        fault_put_source(&l, file->name, line);
    fault_put(&l, "error: signal ");
    fault_put_int(&l, sig);
    fault_put(&l, " in '");
    fault_put(&l, cccc_native.name);
    fault_put(&l, "', which guest code called\n");
    fault_write(&l);
}

static _Noreturn void land(void *env) {
    _longjmp(*(jmp_buf *)env, 1);
}

static void leave_handler(jmp_buf env, void *context) {
#if defined(__APPLE__) && defined(__aarch64__)
    // After a jump out of a handler macOS takes the thread to be on its
    // alternate signal stack for good. Return, to a function that jumps.
    ucontext_t *uc                = context;
    uc->uc_mcontext->__ss.__x[0]  = (uint64_t)(uintptr_t)env;
    uc->uc_mcontext->__ss.__pc    = (uint64_t)(uintptr_t)land;
    uc->uc_mcontext->__ss.__sp    = (uc->uc_mcontext->__ss.__sp - 256) & ~15ull;
#else
    (void)context;
    land(env);
#endif
}

static void run_fault_handler(int sig, siginfo_t *info, void *context) {
    RunGuard *guard = run_guard();
    if (!guard) {
        host_action(sig, info, context);
        return;
    }
    if (was_sent(sig, info, context)) {
        if (guard->vm->vm_sigslots[sig].action == 2)
            _cccc_sig_shim(sig);
        else
            host_action(sig, info, context);
        return;
    }
    if (cccc_native.name && cccc_native.owner != CC_NATIVE_LOCK_FREE) {
        // Past a lock that will not be released there is no going on.
        if (cccc_native.owner == CC_NATIVE_LIBRARY)
            report_library_crash(guard->vm, sig);
        host_action(sig, info, context);
        return;
    }
    guard->signal  = sig;
    guard->addr    = info->si_addr;
    guard->library = cccc_native.name;
    leave_handler(*guard->env, context);
}

static void start_catching(void) {
    if (pthread_key_create(&run_guard_key, NULL) != 0)
        return;
    // SA_NODEFER: a jump out of the handler leaves the signal mask as it was.
    // SA_ONSTACK: the host's handler may count on it.
    struct sigaction action = {.sa_flags =
                                   SA_SIGINFO | SA_NODEFER | SA_ONSTACK};
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = run_fault_handler;
    for (int i = 0; i < RUN_FAULT_SIGNAL_COUNT; i++) {
        sigaction(run_fault_signals[i], NULL, &host_actions[i]);
        sigaction(run_fault_signals[i], &action, NULL);
    }
    __atomic_store_n(&catching, true, __ATOMIC_RELEASE);
}

void cccc_catch_faults(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    if (!__atomic_load_n(&catching, __ATOMIC_ACQUIRE))
        pthread_once(&once, start_catching);
}

static void report_guest_fault(VirtualMachine *vm, const RunGuard *guard,
                               int sig) {
    File *file;
    int   line;
    cc_report(vm, "\n========== BAD MEMORY ACCESS ==========\n");
    if (sig == SIGFPE || sig == SIGILL)
        cc_report(vm, "%s\n", strsignal(sig));
    else
        cc_report(vm, "Address:  %p\n", guard->addr);
    if (guard->library)
        cc_report(vm, "Function: %s\n", guard->library);
    if (vm->pc > 0 &&
        cc_get_source_location(vm, vm->pc, &file, &line, NULL) && file &&
        file->name)
        cc_report(vm, "Source:   %s:%d\n", file->name, line);
    cc_report(vm, "PC:       %u\n", vm->pc);
    cc_report(vm, "=======================================\n");
}

int cccc_set_guest_signal_action(int sig, int action) {
    // run_fault_handler looks at the guest's handler itself.
    if (catching && run_signal_index(sig) >= 0)
        return 0;
    int idx = host_signal_index(sig);
    struct sigaction desired;
    make_guest_action(&desired, action);

    if (idx >= 0 && host_handler_depth > 0) {
        sigset_t block, oldmask;
        sigemptyset(&block);
        sigaddset(&block, sig);
        sigprocmask(SIG_BLOCK, &block, &oldmask);
        saved_actions[idx] = desired;
        sigprocmask(SIG_SETMASK, &oldmask, NULL);
        return 0;
    }
    return sigaction(sig, &desired, NULL);
}

// A guest longjmp out of a callback lands here (cccc_eval_landing_jump): the
// vm_eval that made the native call resumes dispatching at the longjmp target.
typedef struct EvalLanding EvalLanding;
struct EvalLanding {
    jmp_buf          env;
    EvalLanding     *previous;
    HostSignalGuard *guard;
    RunGuard        *run;
    CcNativeCall     native;
    CcSlotSave      *slots;
};

static _Thread_local EvalLanding *eval_landing;

void *cccc_eval_landing_current(void) {
    return eval_landing;
}

void cccc_eval_landing_set(void *landing) {
    eval_landing = landing;
}

void cccc_host_signal_unwind_thread(void) {
    while (active_guard)
        uninstall_host_handlers(active_guard);
    run_guard_set(NULL);
    cccc_native.name = NULL;
    eval_landing     = NULL;
}

// Undoes, while the abandoned frames are still live, what they would have
// undone on return, then continues in the vm_eval that owns `landing`.
_Noreturn void cccc_eval_landing_jump(void *landing) {
    EvalLanding *pad = landing;
    while (active_guard && active_guard != pad->guard)
        uninstall_host_handlers(active_guard);
    run_guard_set(pad->run);
    cccc_native = pad->native;
    cccc_slot_saves_unwind_to(pad->slots);
    eval_landing = pad;
    _longjmp(pad->env, 1);
}

// Undoes what the guest code that crashed left behind. Returns whether it goes
// on, in its own signal handler.
static bool recover(VirtualMachine *vm, RunGuard *guard, EvalLanding *pad,
                    Pc pc) {
    int sig       = guard->signal;
    guard->signal = 0;
    eval_landing  = pad;
    cccc_native   = pad->native;
    cccc_slot_saves_unwind_to(pad->slots);
    run_guard_set(guard);
    if (vm->vm_sigslots[sig].action == 2) {
        _cccc_sig_shim(sig);
        return true;
    }
    vm->pc = pc;
    report_guest_fault(vm, guard, sig);
    vm->runtime_fault    = true;
    vm->runtime_fault_op = "memory access";
    vm->runtime_fault_pc = pc;
    return false;
}

static int eval_with_landing(VirtualMachine *vm, volatile Pc *current_pc,
                             RunGuard *guard) {
    EvalLanding pad;
    pad.previous = eval_landing;
    pad.guard    = active_guard;
    pad.run      = guard ? guard : run_guard();
    pad.native   = cccc_native;
    pad.slots    = cccc_slot_saves;
    eval_landing = &pad;
    if (guard)
        guard->env = &pad.env;
    // A landing resumes dispatch at vm->pc, the longjmp target.
    _setjmp(pad.env);
    int rc = -1;
    if (!guard || !guard->signal || recover(vm, guard, &pad, *current_pc))
        rc = cccc_vm_eval_dispatch(vm, current_pc);
    eval_landing = pad.previous;
    return rc;
}

void *cccc_run_guard_current(void) {
    return run_guard();
}

void cccc_run_guard_restore(void *guard) {
    if (__atomic_load_n(&catching, __ATOMIC_ACQUIRE))
        run_guard_set(guard);
}

// Runs guest code, and ends the run as at any other fault if it crashes.
static int eval_catching(VirtualMachine *vm, volatile Pc *current_pc) {
    RunGuard     guard  = {.vm = vm, .previous = run_guard()};
    const char  *native = cccc_native.name;
    cccc_native.name    = NULL;
    run_guard_set(&guard);
    int rc = eval_with_landing(vm, current_pc, &guard);
    run_guard_set(guard.previous);
    cccc_native.name = native;
    return rc;
}

int vm_eval(VirtualMachine *vm) {
    volatile Pc current_pc = vm ? vm->pc : CCCC_INVALID_PC;
    vm->cycle              = 0;

    bool contained         = vm->dbg.evaluating;
    bool debugger          = !contained && host_signal_debug_active(vm);
    if (!debugger && !contained && (!vm->comptime_depth || vm->embedded))
        return vm->embedded ? eval_catching(vm, &current_pc)
                            : eval_with_landing(vm, &current_pc, NULL);

    // A callback re-entering from a native call starts with no native call of
    // its own active.
    const char *volatile outer_native = cccc_native.name;
    cccc_native.name                  = NULL;
    jmp_buf *const outer = vm->comptime_depth ? vm->error_jmp_buf : NULL;

    for (;;) {
        HostSignalGuard guard;
        memset(&guard, 0, sizeof(guard));
        guard.vm        = vm;
        guard.contained = contained;
        guard.previous = active_guard;

        if (sigsetjmp(guard.env, 1) != 0) {
            uninstall_host_handlers(&guard);
            cccc_native.name = NULL;
            if (outer)
                vm->error_jmp_buf = outer;

            if (guard.guest_resume)
                continue;

            if (guard.native && !debugger && !contained)
                native_fault_exit(vm, guard.signal, guard.native);

            vm->dbg.host_fault_signal = guard.signal;
            vm->pc                    = current_pc;
            if (debugger) {
                handlers_suspended = 1;
                cc_debug_stop(vm, &(DbgStop){.reason = DBG_STOP_HOST_SIGNAL,
                                             .signal = guard.signal,
                                             .addr = (void *)guard.fault_addr});
                handlers_suspended = 0;
            }
            cccc_native.name = outer_native;
            return CCCC_HOST_SIGNAL_RC;
        }

        if (!install_host_handlers(&guard)) {
            cccc_native.name = outer_native;
            return eval_with_landing(vm, &current_pc, NULL);
        }

        // A comptime builtin's compile error longjmps past this frame, and
        // the handlers point into it: take them down on the way out.
        jmp_buf escape;
        if (outer) {
            if (setjmp(escape) != 0) {
                uninstall_host_handlers(&guard);
                cccc_native.name  = outer_native;
                vm->error_jmp_buf = outer;
                longjmp(*outer, 1);
            }
            vm->error_jmp_buf = &escape;
        }

        int rc = eval_with_landing(vm, &current_pc, NULL);
        if (outer)
            vm->error_jmp_buf = outer;
        uninstall_host_handlers(&guard);
        cccc_native.name = outer_native;
        return rc;
    }
}

#else

_Thread_local CcNativeCall cccc_native;

void cccc_catch_faults(void) {}

void *cccc_run_guard_current(void) {
    return NULL;
}

void cccc_run_guard_restore(void *guard) {
    (void)guard;
}

void *cccc_eval_landing_current(void) {
    return NULL;
}

void cccc_host_signal_unwind_thread(void) {}

void cccc_eval_landing_set(void *landing) {
    (void)landing;
}

_Noreturn void cccc_eval_landing_jump(void *landing) {
    (void)landing;
    abort();
}

int cccc_set_guest_signal_action(int sig, int action) {
    void (*handler)(int) = action == 1   ? SIG_IGN
                           : action == 2 ? _cccc_sig_shim
                                         : SIG_DFL;
    return signal(sig, handler) == SIG_ERR ? -1 : 0;
}

int vm_eval(VirtualMachine *vm) {
    volatile Pc current_pc = vm ? vm->pc : CCCC_INVALID_PC;
    vm->cycle              = 0;
    return cccc_vm_eval_dispatch(vm, &current_pc);
}

#endif
