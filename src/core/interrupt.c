/* Interrupting a cc_call or cc_run from a signal handler or another thread. */
#if !defined(_WIN32) && !defined(_WIN64)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "bytecode.h"
#include "vm_runtime.h"
#include "host.h"
#include <errno.h>
#include <fenv.h>
#include <signal.h>

// Interrupts not yet taken and hosts that wait for a GIL, of all VMs. They share _cccc_any_pending, which
// whichever VM polls first clears.
static int waiting;

// The VM whose code this thread runs, for a signal that arrives here.
static _Thread_local VirtualMachine *volatile t_running;

static bool take_request(VirtualMachine *vm) {
    if (!__atomic_exchange_n(&vm->interrupt_requested, 0, __ATOMIC_SEQ_CST))
        return false;
    __atomic_sub_fetch(&waiting, 1, __ATOMIC_SEQ_CST);
    return true;
}

VirtualMachine *cccc_interruptible_begin(VirtualMachine *vm) {
    VirtualMachine *outer = t_running;
    __atomic_add_fetch(&vm->interruptible, 1, __ATOMIC_SEQ_CST);
    t_running = vm;
    return outer;
}

void cccc_interruptible_end(VirtualMachine *vm, VirtualMachine *outer) {
    t_running = outer;
    if (__atomic_sub_fetch(&vm->interruptible, 1, __ATOMIC_SEQ_CST) == 0)
        take_request(vm);
}

void cccc_interrupt_thread_begin(VirtualMachine *vm) {
    t_running = vm;
}

void cc_interrupt(VirtualMachine *vm) {
    if (!vm || !__atomic_load_n(&vm->interruptible, __ATOMIC_SEQ_CST))
        return;
    if (!__atomic_exchange_n(&vm->interrupt_requested, 1, __ATOMIC_SEQ_CST))
        __atomic_add_fetch(&waiting, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_SEQ_CST);
}

void cc_set_interrupt_handler(VirtualMachine *vm, CcInterruptHandler handler,
                              void *user) {
    vm->interrupt_handler = handler;
    vm->interrupt_user    = user;
}

void cccc_gil_acquire_for_host(VirtualMachine *vm) {
    if (cccc_gil_try_acquire(vm))
        return;
    __atomic_add_fetch(&vm->host_waiting, 1, __ATOMIC_SEQ_CST);
    __atomic_add_fetch(&waiting, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_SEQ_CST);
    cccc_gil_acquire(vm);
    __atomic_sub_fetch(&waiting, 1, __ATOMIC_SEQ_CST);
    __atomic_sub_fetch(&vm->host_waiting, 1, __ATOMIC_SEQ_CST);
}

CcInterruptPoll cccc_interrupt_poll(VirtualMachine *vm) {
    if (!__atomic_load_n(&waiting, __ATOMIC_SEQ_CST))
        return CC_INTERRUPT_NONE;
    // Before anything here waits: the request may be another thread's.
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_SEQ_CST);
    // The thread that made the call takes it.
    if (!cccc_thrd_is_main()) {
        if (__atomic_load_n(&vm->interrupt_requested, __ATOMIC_SEQ_CST) ||
            __atomic_load_n(&vm->host_waiting, __ATOMIC_SEQ_CST))
            cccc_thrd_let_main_in(vm);
        return CC_INTERRUPT_WAITING;
    }
    if (cccc_thread_exiting() || !take_request(vm))
        return CC_INTERRUPT_WAITING;
    if (vm->interrupt_handler) {
        // The program was between two instructions of its own.
        int    err = errno;
        fenv_t fp;
        fegetenv(&fp);
        CcNativeCall saved = cccc_native;
        cccc_native.name   = "?";
        cccc_native.owner  = CC_NATIVE_HOST;
        int ends           = vm->interrupt_handler(vm, vm->interrupt_user);
        cccc_native        = saved;
        fesetenv(&fp);
        errno = err;
        if (!ends)
            return CC_INTERRUPT_WAITING;
    }
    CcNestedCall *call = cccc_nested_call_current(vm);
    if (call) {
        call->interrupted = true;
    } else {
        vm->run_ended       = true;
        vm->run_interrupted = true;
        vm->run_end_status  = 128 + SIGINT;
    }
    cccc_thread_exit_begin();
    return CC_INTERRUPT_ENDS;
}

#if defined(_WIN32) || defined(_WIN64)
int cc_interrupt_on_signal(int sig) {
    (void)sig;
    return -1;
}
#else
static struct sigaction previous[CCCC_NSIG];

static void on_signal(int sig, siginfo_t *info, void *context) {
    int             err = errno;
    VirtualMachine *vm  = t_running;
    if (vm)
        cc_interrupt(vm);
    struct sigaction *old = &previous[sig];
    if (old->sa_flags & SA_SIGINFO) {
        old->sa_sigaction(sig, info, context);
    } else if (old->sa_handler == SIG_DFL) {
        if (!vm) {
            sigaction(sig, old, NULL);
            raise(sig);
        }
    } else if (old->sa_handler != SIG_IGN) {
        old->sa_handler(sig);
    }
    errno = err;
}

int cc_interrupt_on_signal(int sig) {
    if (sig <= 0 || sig >= CCCC_NSIG)
        return -1;
    // The handler must not be the first to touch this thread's variable.
    (void)t_running;
    sigset_t block, mask;
    sigemptyset(&block);
    sigaddset(&block, sig);
    pthread_sigmask(SIG_BLOCK, &block, &mask);
    struct sigaction now;
    int              rc = sigaction(sig, NULL, &now);
    if (rc == 0 &&
        !((now.sa_flags & SA_SIGINFO) && now.sa_sigaction == on_signal)) {
        previous[sig]    = now;
        now.sa_flags     = (now.sa_flags | SA_SIGINFO) & ~SA_RESETHAND;
        now.sa_sigaction = on_signal;
        rc               = sigaction(sig, &now, NULL);
    }
    pthread_sigmask(SIG_SETMASK, &mask, NULL);
    return rc;
}
#endif
