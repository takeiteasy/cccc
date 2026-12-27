/*
 CCCC: Comprehensive C Compiler Companion

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "host.h"
#include "race.h"
#include "tooling.h"
#include "tooling.h"
#include "wait_stop.h"

#include <fnmatch.h>
#include <inttypes.h>
#include <pthread.h>
#include <regex.h>
#include <signal.h>
#include <string.h>
#include <sys/time.h>
#ifdef _POSIX_VERSION
#include <sys/wait.h>
#include <unistd.h>
#endif

// Per-run failure state allocated on the stack inside cc_run_tests.
// s_run is set to point at the current run's state before each test loop and
// cleared afterward.  A NULL check in the impl_assert* functions guards against
// calls that arrive outside a test run (e.g. from a [[cccc::comptime]] during
// the comptime pass).
typedef struct {
    jmp_buf   jmp;
    pthread_t owner; // thread that owns jmp; a longjmp from another is UB
    int       failed;
    int       timed_out;
    char      fail_msg[512];
    // The running test, for stopping its threads from the alarm handler.
    VirtualMachine *vm;
    unsigned        epoch;
} CCCCTestRunState;

static CCCCTestRunState     *s_run         = NULL;

static volatile sig_atomic_t s_alarm_fired = 0;
// After the timer fires it refires at this interval until the test is over.
#define TIMEOUT_GRACE_MS 200
#ifdef _POSIX_VERSION
static volatile pid_t s_fork_child_pid = 0;
#endif
static void disarm_timer(void) {
    struct itimerval zero = {{0, 0}, {0, 0}};
    setitimer(ITIMER_REAL, &zero, NULL);
}
static void jump_timed_out(void) {
    disarm_timer(); // the grace-period refire is over
    longjmp(s_run->jmp, 2); // 2 = timeout sentinel
}
static void request_abandon(VirtualMachine *vm, unsigned epoch) {
    __atomic_store_n(&vm->abandon_epoch, epoch, __ATOMIC_SEQ_CST);
    __atomic_store_n(&_cccc_any_pending, 1, __ATOMIC_RELAXED);
}
static void handle_alarm(int sig) {
    (void)sig;
    s_alarm_fired = 1;
#ifdef _POSIX_VERSION
    if (s_fork_child_pid > 0) {
        kill(s_fork_child_pid, SIGKILL);
        return; // waitpid in parent will get EINTR
    }
#endif
    if (!s_run)
        return;
    // The alarm can be delivered to any thread; only the owner may longjmp.
    if (!pthread_equal(pthread_self(), s_run->owner)) {
        pthread_kill(s_run->owner, SIGALRM);
        return;
    }
    // The jump runs at the next VM dispatch poll. The timer fires again after
    // a grace period; a request still untaken then means this thread is stuck
    // in host code, so jump from here.
    switch (cccc_unwind_request(jump_timed_out)) {
        case CCCC_UNWIND_HELD:
            // The hand-off may be waiting on a thread that never releases the
            // GIL.
            if (s_run->vm)
                request_abandon(s_run->vm, s_run->epoch);
            break;
        case CCCC_UNWIND_OVERDUE:
            jump_timed_out();
            break;
        default:
            break;
    }
}

// Stops the guest threads started under `epoch` and never joined: a thread
// that keeps running would write into later tests' state, and a spinning one
// would hold the GIL against them. Returns how many are still blocked after
// the grace period; those exit as soon as they wake. `stopped`, if given,
// counts the threads that were still running.
static int abandon_threads(VirtualMachine *vm, unsigned epoch, int *stopped) {
    if (stopped)
        *stopped = 0;
    if (!vm->test_threads && !vm->race_on) {
        __atomic_store_n(&vm->abandon_epoch, 0, __ATOMIC_SEQ_CST);
        return 0;
    }
    request_abandon(vm, epoch);
    cccc_gil_acquire(vm);
    int blocked = cccc_thrd_reap_abandoned(vm, epoch, 200, stopped);
    cc_race_settle(vm);
    __atomic_store_n(&vm->abandon_epoch, 0, __ATOMIC_SEQ_CST);
    cccc_thrd_main_unwinding(vm);
    cccc_gil_release(vm);
    return blocked;
}

// First failure wins: later ones (e.g. main failing after a worker did) write
// to a throwaway buffer.
static char *fail_slot(void) {
    static _Thread_local char discard[512];
    return s_run->failed ? discard : s_run->fail_msg;
}

// Fails the current test. On the owning thread this longjmps to the harness.
// A guest worker thread instead ends itself, as pthread_exit does, and the
// failure is reported once the test function returns.
static void fail_exit(void) {
    s_run->failed = 1;
    if (pthread_equal(pthread_self(), s_run->owner))
        longjmp(s_run->jmp, 1);
    cccc_thread_exit_begin();
    VirtualMachine *vm = cccc_current_ffi_vm();
    if (vm) {
        vm->regs[REG_A0] = 0;
        vm->pc           = CCCC_INVALID_PC;
    }
}

static void impl_assert(long long cond, long long expr, long long file,
                        long long line) {
    if (!cond) {
        if (!s_run) {
            fprintf(stderr, "Assert called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg), "%s (%s:%lld)",
                 (char *)expr, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_eq(long long a, long long b, long long as, long long bs,
                           long long file, long long line) {
    if (a != b) {
        if (!s_run) {
            fprintf(stderr, "AssertEq called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s != %s (%lld != %lld) (%s:%lld)", (char *)as, (char *)bs, a,
                 b, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_neq(long long a, long long b, long long as,
                            long long bs, long long file, long long line) {
    if (a == b) {
        if (!s_run) {
            fprintf(stderr, "AssertNeq called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s == %s (both %lld) (%s:%lld)", (char *)as, (char *)bs, a,
                 (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_null(long long p, long long ps, long long file,
                             long long line) {
    if (p != 0) {
        if (!s_run) {
            fprintf(stderr, "AssertNull called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s is not null (%s:%lld)", (char *)ps, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_not_null(long long p, long long ps, long long file,
                                 long long line) {
    if (p == 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertNotNull called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg), "%s is null (%s:%lld)",
                 (char *)ps, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_streq(long long a, long long b, long long as,
                              long long bs, long long file, long long line) {
    if (strcmp((char *)a, (char *)b) != 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertStrEq called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s != %s (\"%s\" != \"%s\") (%s:%lld)", (char *)as,
                 (char *)bs, (char *)a, (char *)b, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_false(long long cond, long long expr, long long file,
                              long long line) {
    if (cond) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertFalse called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg), "!%s (%s:%lld)",
                 (char *)expr, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_fail(long long file, long long line) {
    if (!s_run) {
        fprintf(stderr, "AssertFail called outside a test run at %s:%lld\n",
                (char *)file, line);
        return;
    }
    snprintf(fail_slot(), sizeof(s_run->fail_msg), "forced failure (%s:%lld)",
             (char *)file, line);
    fail_exit();
}

static void impl_assert_fail_msg(long long msg, long long file,
                                 long long line) {
    if (!s_run) {
        fprintf(stderr, "AssertFailMsg called outside a test run at %s:%lld\n",
                (char *)file, line);
        return;
    }
    snprintf(fail_slot(), sizeof(s_run->fail_msg), "%s (%s:%lld)", (char *)msg,
             (char *)file, line);
    fail_exit();
}

static void impl_assert_gt(long long a, long long b, long long as, long long bs,
                           long long file, long long line) {
    if (!(a > b)) {
        if (!s_run) {
            fprintf(stderr, "AssertGt called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s <= %s (%lld <= %lld) (%s:%lld)", (char *)as, (char *)bs, a,
                 b, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_lt(long long a, long long b, long long as, long long bs,
                           long long file, long long line) {
    if (!(a < b)) {
        if (!s_run) {
            fprintf(stderr, "AssertLt called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s >= %s (%lld >= %lld) (%s:%lld)", (char *)as, (char *)bs, a,
                 b, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_ge(long long a, long long b, long long as, long long bs,
                           long long file, long long line) {
    if (!(a >= b)) {
        if (!s_run) {
            fprintf(stderr, "AssertGe called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s < %s (%lld < %lld) (%s:%lld)", (char *)as, (char *)bs, a,
                 b, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_le(long long a, long long b, long long as, long long bs,
                           long long file, long long line) {
    if (!(a <= b)) {
        if (!s_run) {
            fprintf(stderr, "AssertLe called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s > %s (%lld > %lld) (%s:%lld)", (char *)as, (char *)bs, a,
                 b, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_within(long long delta, long long expected,
                               long long actual, long long ds, long long es,
                               long long as, long long file, long long line) {
    long long diff = expected - actual;
    if (diff < 0)
        diff = -diff;
    if (diff > delta) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertWithin called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s |%s - %s| = %lld > %s (%lld) (%s:%lld)", (char *)as,
                 (char *)es, (char *)as, diff, (char *)ds, delta, (char *)file,
                 line);
        fail_exit();
    }
}

static void impl_assert_streq_len(long long a, long long b, long long len,
                                  long long as, long long bs, long long file,
                                  long long line) {
    if (strncmp((char *)a, (char *)b, (size_t)len) != 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertStrEqLen called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s != %s (first %lld chars differ) (%s:%lld)", (char *)as,
                 (char *)bs, len, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_mem_eq(long long expected, long long actual,
                               long long len, long long es, long long as,
                               long long file, long long line) {
    if (memcmp((void *)expected, (void *)actual, (size_t)len) != 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertMemEq called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s != %s (%lld bytes differ) (%s:%lld)", (char *)es,
                 (char *)as, len, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_float_within(double delta, double expected,
                                     double actual, long long ds, long long es,
                                     long long as, long long file,
                                     long long line) {
    double diff = expected - actual;
    if (diff < 0)
        diff = -diff;
    if (diff > delta) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertFloatWithin called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s |%s - %s| = %g > %s (%g) (%s:%lld)", (char *)as,
                 (char *)es, (char *)as, diff, (char *)ds, delta, (char *)file,
                 line);
        fail_exit();
    }
}

static void impl_assert_double_within(double delta, double expected,
                                      double actual, long long ds, long long es,
                                      long long as, long long file,
                                      long long line) {
    // Identical to impl_assert_float_within — the C ABI for doubles is the
    // same.
    impl_assert_float_within(delta, expected, actual, ds, es, as, file, line);
}

static void impl_assert_bits(long long mask, long long expected,
                             long long actual, long long ms, long long es,
                             long long as, long long file, long long line) {
    if ((actual & mask) != (expected & mask)) {
        if (!s_run) {
            fprintf(stderr, "AssertBits called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s & %s = 0x%llx != %s & %s = 0x%llx (%s:%lld)", (char *)as,
                 (char *)ms, (unsigned long long)(actual & mask), (char *)es,
                 (char *)ms, (unsigned long long)(expected & mask),
                 (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_bit_high(long long bit, long long actual, long long bs,
                                 long long as, long long file, long long line) {
    if (!(actual & (1LL << bit))) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertBitHigh called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s bit %lld of %s is low (%s:%lld)", (char *)bs, bit,
                 (char *)as, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_bit_low(long long bit, long long actual, long long bs,
                                long long as, long long file, long long line) {
    if (actual & (1LL << bit)) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertBitLow called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s bit %lld of %s is high (%s:%lld)", (char *)bs, bit,
                 (char *)as, (char *)file, line);
        fail_exit();
    }
}

static void impl_assert_eq_array(long long expected, long long actual,
                                 long long elem_size, long long count,
                                 long long es, long long as, long long file,
                                 long long line) {
    size_t total = (size_t)elem_size * (size_t)count;
    if (memcmp((void *)expected, (void *)actual, total) != 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertArrayEq called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s[0..%lld] != %s[0..%lld] (%lld bytes differ) (%s:%lld)",
                 (char *)es, count - 1, (char *)as, count - 1, (long long)total,
                 (char *)file, line);
        fail_exit();
    }
}

// Message-appending variants — append msg to the fail message after the main
// diagnostic.

static void impl_assert_msg(long long cond, long long expr, long long msg,
                            long long file, long long line) {
    if (!cond) {
        if (!s_run) {
            fprintf(stderr, "AssertMsg called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg), "%s (%s:%lld) - %s",
                 (char *)expr, (char *)file, line, (char *)msg);
        fail_exit();
    }
}

static void impl_assert_eq_msg(long long a, long long b, long long as,
                               long long bs, long long msg, long long file,
                               long long line) {
    if (a != b) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertEqMsg called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s != %s (%lld != %lld) (%s:%lld) - %s", (char *)as,
                 (char *)bs, a, b, (char *)file, line, (char *)msg);
        fail_exit();
    }
}

static void impl_assert_streq_msg(long long a, long long b, long long as,
                                  long long bs, long long msg, long long file,
                                  long long line) {
    if (strcmp((char *)a, (char *)b) != 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertStrEqMsg called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s != %s (\"%s\" != \"%s\") (%s:%lld) - %s", (char *)as,
                 (char *)bs, (char *)a, (char *)b, (char *)file, line,
                 (char *)msg);
        fail_exit();
    }
}

static void impl_assert_null_msg(long long p, long long ps, long long msg,
                                 long long file, long long line) {
    if (p != 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertNullMsg called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s is not null (%s:%lld) - %s", (char *)ps, (char *)file,
                 line, (char *)msg);
        fail_exit();
    }
}

static void impl_assert_not_null_msg(long long p, long long ps, long long msg,
                                     long long file, long long line) {
    if (p == 0) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertNotNullMsg called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s is null (%s:%lld) - %s", (char *)ps, (char *)file, line,
                 (char *)msg);
        fail_exit();
    }
}

static void impl_assert_bits_msg(long long mask, long long expected,
                                 long long actual, long long ms, long long es,
                                 long long as, long long msg, long long file,
                                 long long line) {
    if ((actual & mask) != (expected & mask)) {
        if (!s_run) {
            fprintf(stderr,
                    "AssertBitsMsg called outside a test run at %s:%lld\n",
                    (char *)file, line);
            return;
        }
        snprintf(fail_slot(), sizeof(s_run->fail_msg),
                 "%s & %s = 0x%llx != %s & %s = 0x%llx (%s:%lld) - %s",
                 (char *)as, (char *)ms, (unsigned long long)(actual & mask),
                 (char *)es, (char *)ms, (unsigned long long)(expected & mask),
                 (char *)file, line, (char *)msg);
        fail_exit();
    }
}

// Register native assertion functions so the compiler can emit FFI calls to
// them. Must be called before cc_compile (but after cc_execute_inline_macros
// to avoid registering these symbols during the comptime pass).
void cc_load_test_runtime(VirtualMachine *vm) {
    cc_register_cfunc(vm, "__builtin_assert", (void *)impl_assert, 4, 0);
    cc_register_cfunc(vm, "__builtin_assert_false", (void *)impl_assert_false,
                      4, 0);
    cc_register_cfunc(vm, "__builtin_assert_fail", (void *)impl_assert_fail, 2,
                      0);
    cc_register_cfunc(vm, "__builtin_assert_fail_msg",
                      (void *)impl_assert_fail_msg, 3, 0);
    cc_register_cfunc(vm, "__builtin_assert_eq", (void *)impl_assert_eq, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_neq", (void *)impl_assert_neq, 6,
                      0);
    cc_register_cfunc(vm, "__builtin_assert_gt", (void *)impl_assert_gt, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_lt", (void *)impl_assert_lt, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_ge", (void *)impl_assert_ge, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_le", (void *)impl_assert_le, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_within", (void *)impl_assert_within,
                      8, 0);
    cc_register_cfunc(vm, "__builtin_assert_null", (void *)impl_assert_null, 4,
                      0);
    cc_register_cfunc(vm, "__builtin_assert_not_null",
                      (void *)impl_assert_not_null, 4, 0);
    cc_register_cfunc(vm, "__builtin_assert_streq", (void *)impl_assert_streq,
                      6, 0);
    cc_register_cfunc(vm, "__builtin_assert_streq_len",
                      (void *)impl_assert_streq_len, 7, 0);
    cc_register_cfunc(vm, "__builtin_assert_mem_eq", (void *)impl_assert_mem_eq,
                      7, 0);
    cc_register_cfunc(vm, "__builtin_assert_float_within",
                      (void *)impl_assert_float_within, 8, 0);
    cc_register_cfunc(vm, "__builtin_assert_double_within",
                      (void *)impl_assert_double_within, 8, 0);
    cc_register_cfunc(vm, "__builtin_assert_bits", (void *)impl_assert_bits, 8,
                      0);
    cc_register_cfunc(vm, "__builtin_assert_bit_high",
                      (void *)impl_assert_bit_high, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_bit_low",
                      (void *)impl_assert_bit_low, 6, 0);
    cc_register_cfunc(vm, "__builtin_assert_eq_array",
                      (void *)impl_assert_eq_array, 8, 0);
    cc_register_cfunc(vm, "__builtin_assert_msg", (void *)impl_assert_msg, 5,
                      0);
    cc_register_cfunc(vm, "__builtin_assert_eq_msg", (void *)impl_assert_eq_msg,
                      7, 0);
    cc_register_cfunc(vm, "__builtin_assert_streq_msg",
                      (void *)impl_assert_streq_msg, 7, 0);
    cc_register_cfunc(vm, "__builtin_assert_null_msg",
                      (void *)impl_assert_null_msg, 5, 0);
    cc_register_cfunc(vm, "__builtin_assert_not_null_msg",
                      (void *)impl_assert_not_null_msg, 5, 0);
    cc_register_cfunc(vm, "__builtin_assert_bits_msg",
                      (void *)impl_assert_bits_msg, 9, 0);
}

// Returns the display name for a test (name = "..." or C function name).
static const char *test_display_name(const TestFnRecord *r) {
    return r->display_name ? r->display_name : r->name;
}

// Find a compiled function object by C name.
static Obj *find_fn(Obj *prog, const char *name) {
    for (Obj *o = prog; o; o = o->next)
        if (o->is_function && o->name && strcmp(o->name, name) == 0)
            return o;
    return NULL;
}

// Returns true if `suite` matches `filter` for --test-suite filtering.
// Matching rules (filter is never NULL when this is called):
//   - Exact match: suite == filter
//   - Prefix match: suite starts with filter followed by '/' (sub-suite
//   selection)
//   - Glob match: filter contains glob metacharacters (*?[), use fnmatch
// Hook suite matching: exact by default; when a hook has inherit=true it uses
// suite_matches so the hook covers the named suite and all sub-suites.
static bool suite_matches(const char *suite, const char *filter) {
    const char *s = suite ? suite : "";
    if (strpbrk(filter, "*?["))
        return fnmatch(filter, s, 0) == 0;
    size_t n = strlen(filter);
    return strncmp(s, filter, n) == 0 && (s[n] == '\0' || s[n] == '/');
}

// A VM runtime error (division by zero, invalid call target, double free,
// ...) inside a [[cccc::test]] body silently aborted the test --
// cc_run_at's return value was discarded entirely, so execution simply
// stopped mid-body and TAP still reported "ok". Checked immediately after
// every in-process run. On a fault, formats a message naming the
// opcode that aborted -- the error's own diagnostic banner (printed by
// the op handler itself, e.g. "DIVISION BY ZERO") already
// reached stdout directly above wherever this message surfaces. Also
// reports a host signal (vm->dbg.host_fault_signal), the same discard site
// previously swallowing that too.
static bool test_took_runtime_fault(const CcRunResult *result, char *buf,
                                    size_t n) {
    if (result->host_signal > 0) {
        snprintf(buf, n, "aborted by host signal %d",
                 result->host_signal);
        return true;
    }
    if (result->fault) {
        snprintf(buf, n,
                 "VM runtime error (%s at pc %lld) -- see the "
                 "diagnostic above",
                 result->fault_op ? result->fault_op : "<unknown>",
                 (long long)result->fault_pc);
        return true;
    }
    return false;
}

// Run a single hook function by name (no-op if not found).
static void run_hook(VirtualMachine *vm, Obj *prog, const char *fn_name) {
    Obj *fn = find_fn(prog, fn_name);
    if (fn) {
        CcRunResult result = {0};
        cc_run_at_result(vm, (Pc)obj_fn(fn)->code_addr, 0, NULL, &result);
        char fail_msg[512];
        if (s_run &&
            test_took_runtime_fault(&result, fail_msg, sizeof(fail_msg))) {
            snprintf(fail_slot(), sizeof(s_run->fail_msg), "%s", fail_msg);
            fail_exit();
        }
    }
}

// Whether hook `s` applies to a test. Without `inherit` the suite must match
// exactly; a hook that names no suite, or no pattern, takes any.
static bool hook_covers(const TestSetupRecord *s, const char *suite,
                        const char *disp) {
    if (s->suite) {
        if (!suite)
            return false;
        if (s->inherit ? !suite_matches(suite, s->suite)
                       : strcmp(s->suite, suite) != 0)
            return false;
    }
    return !s->name_pat || (disp && fnmatch(s->name_pat, disp, 0) == 0);
}

// Run all matching per-test setup or teardown hooks.
// suite and disp are the current test's context; NULL suite means no active
// suite.
static void run_hooks(VirtualMachine *vm, Obj *prog, TestSetupRecord *setups,
                      bool is_teardown, const char *suite, const char *disp) {
    for (TestSetupRecord *s = setups; s; s = s->next)
        if (s->is_teardown == is_teardown && !s->once &&
            hook_covers(s, suite, disp))
            run_hook(vm, prog, s->fn_name);
}

// Runs `only`, or every matching hook when it is NULL, in an isolated setjmp
// context so that Assert failures are caught safely regardless of whether s_run
// is currently live.  Returns true if all hooks completed without failure.  If
// fail_msg_out is non-NULL and a failure occurs, the message (up to 511 chars)
// is written there.
static bool run_guarded(VirtualMachine *vm, Obj *prog, const char *only,
                        TestSetupRecord *setups, bool is_teardown,
                        const char *suite, const char *disp,
                        char fail_msg_out[512]) {
    CCCCTestRunState guard;
    guard.failed            = 0;
    guard.owner             = pthread_self();
    guard.timed_out         = 0;
    guard.fail_msg[0]       = '\0';
    guard.vm                = NULL;

    CCCCTestRunState *saved = s_run;
    s_run                   = &guard;
    CcUnwindPoint unwind;
    cccc_unwind_point_save(vm, &unwind);
    int jval = setjmp(guard.jmp);
    if (jval == 0) {
        if (only)
            run_hook(vm, prog, only);
        else
            run_hooks(vm, prog, setups, is_teardown, suite, disp);
    } else {
        cccc_unwind_point_restore(vm, &unwind);
        guard.failed = 1;
    }
    s_run = saved;

    if (guard.failed && fail_msg_out)
        strncpy(fail_msg_out, guard.fail_msg, 511);

    return !guard.failed;
}

static bool run_hooks_guarded(VirtualMachine *vm, Obj *prog,
                              TestSetupRecord *setups, bool is_teardown,
                              const char *suite, const char *disp,
                              char fail_msg_out[512]) {
    return run_guarded(vm, prog, NULL, setups, is_teardown, suite, disp,
                       fail_msg_out);
}

// A once-setup hook. It stays open until the tests leave its suite, or to the
// end of the run when it names none. Tests that enter the suite again open it
// again.
typedef struct {
    TestSetupRecord *hook; // points into the local setups copy
    bool             open;
    int              order; // position among the setups run so far
    char            *snap;  // state after a suite hook's setup
} OnceHook;

typedef struct {
    TestSetupRecord *hook;
    bool             armed; // something it covers ran since it last did
} OnceTeardown;

typedef struct {
    VirtualMachine *vm;
    Obj            *prog;
    CcTestFormat    fmt;
    OnceHook       *hooks;
    int             n;
    OnceTeardown   *teardowns;
    int             n_teardowns;
    int             next_order;
    // State outside any suite hook: as compiled, and as hooks without a suite
    // left it (the same buffer until one runs). A snapshot is the data segment
    // followed by main's thread-locals.
    char           *base_snap;
    char           *cur_snap;
    size_t          data_size;
    size_t          tls_size;
} OnceHooks;

static char *new_snap(const OnceHooks *o) {
    return malloc(o->data_size + o->tls_size + 1);
}

static void take_snap(const OnceHooks *o, char *snap) {
    memcpy(snap, o->vm->data_seg, o->data_size);
    cc_tls_sync(o->vm);
    if (o->tls_size)
        memcpy(snap + o->data_size, o->vm->main_tls_seg, o->tls_size);
}

// The snapshot of the suite hook opened last, or the one outside any suite.
static char **once_snap(OnceHooks *o) {
    OnceHook *last = NULL;
    for (int i = 0; i < o->n; i++) {
        OnceHook *h = &o->hooks[i];
        if (h->open && h->snap && (!last || h->order > last->order))
            last = h;
    }
    return last ? &last->snap : &o->cur_snap;
}

static void once_restore_data(OnceHooks *o) {
    const char *snap = *once_snap(o);
    memcpy(o->vm->data_seg, snap, o->data_size);
    if (o->tls_size)
        memcpy(o->vm->main_tls_seg, snap + o->data_size, o->tls_size);
}

static bool once_teardown_covers(const TestSetupRecord *t,
                                 const TestSetupRecord *setup) {
    if (t->suite &&
        (!setup->suite || (t->inherit ? !suite_matches(setup->suite, t->suite)
                                      : strcmp(setup->suite, t->suite) != 0)))
        return false;
    return !t->name_pat ||
           (setup->name_pat && strcmp(t->name_pat, setup->name_pat) == 0);
}

// A hook without a suite outlives the suite it first runs in: gives the globals
// it changed since `before` to the snapshots around that suite. Whole globals,
// so that no value is a mix of two.
static void once_carry_out(OnceHooks *o, const char *before) {
    for (Obj *var = o->prog; var; var = var->next) {
        if (var->is_function || var->ty->size <= 0)
            continue;
        size_t size = (size_t)var->ty->size;
        size_t at   = (size_t)var->offset + (var->is_tls ? o->data_size : 0);
        char  *now  = (var->is_tls ? o->vm->main_tls_seg : o->vm->data_seg) +
                     var->offset;
        if (!memcmp(now, before + at, size))
            continue;
        if (o->cur_snap == o->base_snap) {
            o->cur_snap = new_snap(o);
            memcpy(o->cur_snap, o->base_snap, o->data_size + o->tls_size);
        }
        memcpy(o->cur_snap + at, now, size);
        for (int i = 0; i < o->n; i++)
            if (o->hooks[i].snap && o->hooks[i].snap != before)
                memcpy(o->hooks[i].snap + at, now, size);
    }
}

// Runs the setup and takes the snapshot later tests start from. A failed setup
// leaves the hook closed, so the next test it covers tries again.
static bool once_open(OnceHooks *o, OnceHook *h, char fail_msg[512]) {
    once_restore_data(o);
    if (!run_guarded(o->vm, o->prog, h->hook->fn_name, NULL, false, NULL, NULL,
                     fail_msg))
        return false;
    char **snap = h->hook->suite ? &h->snap : once_snap(o);
    if (!h->hook->suite && snap != &o->cur_snap)
        once_carry_out(o, *snap);
    if (!*snap || *snap == o->base_snap)
        *snap = new_snap(o);
    take_snap(o, *snap);
    h->open  = true;
    h->order = o->next_order++;
    for (int i = 0; i < o->n_teardowns; i++)
        if (once_teardown_covers(o->teardowns[i].hook, h->hook))
            o->teardowns[i].armed = true;
    return true;
}

// The setups covering a test: those for the whole run first, so that every
// suite's snapshot includes them, and name patterns last.
static bool once_open_for(OnceHooks *o, const char *suite, const char *disp,
                          char fail_msg[512]) {
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < o->n; i++) {
            TestSetupRecord *s = o->hooks[i].hook;
            if (pass == (s->suite ? 1 : s->name_pat ? 2 : 0) &&
                !o->hooks[i].open && hook_covers(s, suite, disp) &&
                !once_open(o, &o->hooks[i], fail_msg))
                return false;
        }
    for (int i = 0; i < o->n_teardowns; i++)
        if (hook_covers(o->teardowns[i].hook, suite, disp))
            o->teardowns[i].armed = true;
    return true;
}

static void run_once_teardown(OnceHooks *o, const TestSetupRecord *s) {
    if (run_guarded(o->vm, o->prog, s->fn_name, NULL, true, NULL, NULL, NULL))
        return;
    const char *lead = o->fmt == TEST_FORMAT_TAP ? "#" : "  !";
    if (o->fmt == TEST_FORMAT_JSON)
        return;
    if (s->suite)
        printf("%s once-teardown for suite \"%s\" failed\n", lead, s->suite);
    else
        printf("%s once-teardown \"%s\" failed\n", lead, s->fn_name);
}

// Teardowns run innermost suite first. Those due together are nested, so the
// longer name is the inner one.
static int teardown_rank(const TestSetupRecord *s) {
    return s->suite ? 2 + (int)strlen(s->suite) : s->name_pat ? 1 : 0;
}

// Closes the hooks whose suite subtree does not hold `suite`; every hook when
// `all`. "Subtree" ignores the hook's inherit flag, so a hook on "a" stays
// open across an "a/b" dip instead of running twice.
static void once_leave(OnceHooks *o, const char *suite, bool all) {
    for (;;) {
        OnceTeardown *next = NULL;
        for (int i = 0; i < o->n_teardowns; i++) {
            OnceTeardown *t = &o->teardowns[i];
            if (t->armed &&
                (all || (t->hook->suite &&
                         !suite_matches(suite, t->hook->suite))) &&
                (!next || teardown_rank(t->hook) > teardown_rank(next->hook)))
                next = t;
        }
        if (!next)
            break;
        next->armed = false;
        run_once_teardown(o, next->hook);
    }
    for (int i = 0; i < o->n; i++) {
        OnceHook *h = &o->hooks[i];
        if (h->open && (all || (h->hook->suite &&
                                !suite_matches(suite, h->hook->suite)))) {
            h->open = false;
            free(h->snap);
            h->snap = NULL;
        }
    }
}

// Before a recompile: threads that hooks left running would carry on in the
// replaced bytecode. Each round has its own epoch, so a thread that stays
// blocked is waited for once. Epochs of tests count up from 1.
static void end_hook_threads(VirtualMachine *vm) {
    int stopped;
    int blocked = abandon_threads(vm, vm->thread_epoch, &stopped);
    vm->thread_epoch--;
    if (stopped)
        fprintf(stderr,
                "# setup and teardown hooks left %d guest thread(s) running; "
                "stopped to recompile for a test's flags\n",
                stopped);
    if (blocked)
        fprintf(stderr,
                "# %d of them still blocked; they end when they wake\n",
                blocked);
}

// Escapes a string for JSON output (writes to buf, returns buf).
static const char *json_esc(const char *s, char *buf, size_t size) {
    size_t i = 0, j = 0;
    while (s[i] && j + 6 < size) {
        if (s[i] == '\\') {
            buf[j++] = '\\';
            buf[j++] = '\\';
            i++;
        } else if (s[i] == '"') {
            buf[j++] = '\\';
            buf[j++] = '"';
            i++;
        } else if (s[i] == '\n') {
            buf[j++] = '\\';
            buf[j++] = 'n';
            i++;
        } else if (s[i] == '\r') {
            buf[j++] = '\\';
            buf[j++] = 'r';
            i++;
        } else if (s[i] == '\t') {
            buf[j++] = '\\';
            buf[j++] = 't';
            i++;
        } else {
            buf[j++] = s[i];
            i++;
        }
    }
    buf[j] = '\0';
    return buf;
}

static void emit_test_result(CcTestFormat fmt, const char *name,
                             const char *suite, const char *status,
                             const char *message, bool *json_first,
                             int test_num) {
    char ebuf[4096];
    switch (fmt) {
        case TEST_FORMAT_TAP:
            if (strcmp(status, "skip") == 0) {
                printf("not ok %d - %s # SKIP (not found in compiled output)\n",
                       test_num, name);
            } else if (strcmp(status, "timeout") == 0) {
                printf("not ok %d - %s # TIMEOUT\n", test_num, name);
            } else if (message) {
                printf("not ok %d - %s\n", test_num, name);
                printf("  ---\n  message: %s\n  ...\n", message);
            } else {
                printf("ok %d - %s\n", test_num, name);
            }
            break;
        case TEST_FORMAT_PLAIN: {
            const char *prefix;
            if (strcmp(status, "pass") == 0)
                prefix = "  \xe2\x9c\x93";
            else if (strcmp(status, "neg_pass") == 0)
                prefix = "  \xe2\x9c\x93";
            else if (strcmp(status, "skip") == 0)
                prefix = "  -";
            else
                prefix = "  \xe2\x9c\x97";
            if (message)
                printf("%s %s (%s)\n", prefix, name, message);
            else if (strcmp(status, "timeout") == 0)
                printf("%s %s (TIMEOUT)\n", prefix, name);
            else if (strcmp(status, "neg_pass") == 0)
                printf("%s %s (correctly rejected)\n", prefix, name);
            else
                printf("%s %s\n", prefix, name);
            break;
        }
        case TEST_FORMAT_JSON:
            if (!*json_first)
                printf(",\n");
            *json_first = false;
            printf("  {\"name\":\"%s\"", json_esc(name, ebuf, sizeof(ebuf)));
            if (suite)
                printf(",\"suite\":\"%s\"",
                       json_esc(suite, ebuf, sizeof(ebuf)));
            printf(",\"status\":\"%s\"", status);
            if (message)
                printf(",\"message\":\"%s\"",
                       json_esc(message, ebuf, sizeof(ebuf)));
            printf("}");
            break;
    }
}

// Thin wrapper used inside cc_run_tests to build ordered/filtered lists without
// copying TestFnRecord.  Pointing at the original record means new fields are
// always visible — no manual sync required.
typedef struct TestListNode {
    TestFnRecord        *rec;
    struct TestListNode *next;
} TestListNode;

// capture_open: an unlinked temp file to stand in for stdout or stderr while a
// test runs. A pipe cannot serve here: nothing drains it until the test body
// returns, so a test writing more than one pipe buffer blocks in write(), and
// it never reaches EOF while a process that inherited the fd is still alive --
// a sanitizer's symbolizer outlives the test that spawned it. Returns -1 when
// no temp file can be made, which turns capture off for that test.
#ifdef _POSIX_VERSION
static int capture_open(void) {
    const char *dir = getenv("TMPDIR");
    char        path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/cccc-capture-XXXXXX",
             dir && dir[0] ? dir : "/tmp");
    int fd = mkstemp(path);
    if (fd < 0)
        return -1;
    unlink(path);
    return fd;
}

// capture_read: read a capture file back from the start and close it. The
// caller must free the returned buffer. Returns "" (not NULL) on empty or
// error so pattern checks always have a valid string to match against.
static char *capture_read(int fd) {
    char   tmp[4096];
    size_t total = 0;
    char  *buf   = malloc(1);
    buf[0]       = '\0';
    if (fd >= 0 && lseek(fd, 0, SEEK_SET) == 0) {
        ssize_t n;
        while ((n = read(fd, tmp, sizeof(tmp))) > 0) {
            buf = realloc(buf, total + (size_t)n + 1);
            memcpy(buf + total, tmp, (size_t)n);
            total += (size_t)n;
        }
    }
    buf[total] = '\0';
    if (fd >= 0)
        close(fd);
    return buf;
}

// check_output_pattern: compile POSIX ERE and search buf.
// negate=false: FAIL if pattern does NOT match.
// negate=true:  FAIL if pattern DOES match.
// Returns true on success (assertion passes), false on failure.
// On failure writes a message into fail_msg[512].
static bool check_output_pattern(const char *pat, const char *buf, bool negate,
                                 const char *label, char fail_msg[512]) {
    if (!pat)
        return true;
    if (!buf)
        buf = "";
    regex_t re;
    int     rc = regcomp(&re, pat, REG_EXTENDED);
    if (rc != 0) {
        char errbuf[128];
        regerror(rc, &re, errbuf, sizeof(errbuf));
        snprintf(fail_msg, 512, "%s \"%s\" (regex error: %s)", label, pat,
                 errbuf);
        return false;
    }
    int matched = (regexec(&re, buf, 0, NULL, 0) == 0);
    regfree(&re);
    if (!negate && !matched) {
        snprintf(fail_msg, 512, "%s \"%s\"", label, pat);
        return false;
    }
    if (negate && matched) {
        snprintf(fail_msg, 512, "%s \"%s\"", label, pat);
        return false;
    }
    return true;
}
#endif

// --- RET_STRUCT comparison ---------------------------------

//
// A return= compound-literal assertion is compared recursively against the
// captured return buffer: cmp_ret_aggregate walks a struct/union/array
// type, cmp_ret_value dispatches one member/element (scalar vs. nested
// aggregate), and cmp_ret_scalar reads one leaf value. Every function also
// renders the "got" side of a failure message into a caller-supplied
// bounded buffer via sb_appendf.

// Bounded string-builder append: truncates cleanly on overflow instead of
// overrunning a fixed-size "got" rendering buffer.
static void sb_appendf(char *dst, size_t cap, const char *fmt, ...) {
    size_t len = strlen(dst);
    if (len >= cap)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dst + len, cap - len, fmt, ap);
    va_end(ap);
}

static bool cmp_ret_aggregate(const char *buf, int base_off, Type *ty,
                              const TestRetField *expected, double eps,
                              char *got, size_t got_cap);

// Compare one scalar leaf value (struct member or array element) of type
// `mty` living at `addr` against expected field `ef` (NULL => expect
// zero/default). Writes the rendered actual value (no field name prefix)
// into field_val/field_val_cap. Returns whether it matched.
static bool cmp_ret_scalar(const char *addr, Type *mty, const Member *bf,
                           const TestRetField *ef, double eps, char *field_val,
                           size_t field_val_cap) {
    if (mty->kind == TY_LDOUBLE) {
        // The VM keeps a long double as a plain double in its (possibly
        // 16-byte) slot.
        double actual = 0.0;
        memcpy(&actual, addr, sizeof(actual));
        double expect = 0.0;
        if (ef)
            expect = (ef->kind == RET_INT) ? (double)ef->val.i : ef->val.f;
        snprintf(field_val, field_val_cap, "%g", actual);
        return (actual - expect < eps && expect - actual < eps);
    }
    if (mty->kind == TY_FLOAT) {
        float fv = 0.0f;
        memcpy(&fv, addr, sizeof(fv));
        double actual = (double)fv;
        double expect = 0.0;
        if (ef)
            expect = (ef->kind == RET_INT) ? (double)ef->val.i : ef->val.f;
        snprintf(field_val, field_val_cap, "%g", actual);
        return (actual - expect < eps && expect - actual < eps);
    }
    if (mty->kind == TY_DOUBLE) {
        double actual = 0.0;
        memcpy(&actual, addr, sizeof(actual));
        double expect = 0.0;
        if (ef)
            expect = (ef->kind == RET_INT) ? (double)ef->val.i : ef->val.f;
        snprintf(field_val, field_val_cap, "%g", actual);
        return (actual - expect < eps && expect - actual < eps);
    }
    if (mty->kind == TY_PTR && ef && ef->kind == RET_STR) {
        // char* field compared with strcmp
        uintptr_t ptr_val = 0;
        memcpy(&ptr_val, addr, sizeof(uintptr_t));
        char       *actual = (char *)ptr_val;
        const char *expect = ef->val.s;
        int         cmp = (actual && expect) ? strcmp(actual, expect)
                                             : (actual ? 1 : (expect ? -1 : 0));
        snprintf(field_val, field_val_cap, "\"%s\"",
                 actual ? actual : "(null)");
        return cmp == 0;
    }
    // Integer (any size up to 8 bytes) -- also the fallback for a RET_STR
    // expectation against a non-pointer member, which is a kind mismatch.
    int64_t actual = 0;
    int     sz     = mty->size < 8 ? mty->size : 8;
    if (sz <= 0)
        sz = 1;
    if (bf && bf->is_bitfield && bf->bit_width > 0 && bf->bit_width <= 64) {
        uint64_t uv = 0;
        memcpy(&uv, addr, sz);
        uv >>= bf->bit_offset;
        if (bf->bit_width < 64) {
            uv &= (UINT64_C(1) << bf->bit_width) - 1;
            if (!mty->is_unsigned && (uv >> (bf->bit_width - 1)) & 1)
                uv |= ~UINT64_C(0) << bf->bit_width;
        }
        actual = (int64_t)uv;
    } else if (mty->is_unsigned) {
        uint64_t uv = 0;
        memcpy(&uv, addr, sz);
        actual = (int64_t)uv;
    } else {
        uint64_t uv = 0;
        memcpy(&uv, addr, sz);
        int shift = (8 - sz) * 8;
        if (shift > 0 && shift < 64)
            actual = (int64_t)((int64_t)(uv << shift) >> shift);
        else
            actual = (int64_t)uv;
    }
    snprintf(field_val, field_val_cap, "%" PRId64, actual);
    if (ef && ef->kind == RET_STR)
        return false; // kind mismatch: string expected
    int64_t expect = 0;
    if (ef)
        expect = (ef->kind == RET_FLOAT) ? (int64_t)ef->val.f : ef->val.i;
    return actual == expect;
}

// Dispatch one member/element: a nested struct/union/array recurses via
// cmp_ret_aggregate, everything else is a scalar leaf via cmp_ret_scalar.
// Appends the rendered actual value to got/got_cap either way.
static bool cmp_ret_value(const char *buf, int base_off, Type *ty,
                          const Member *bf, const TestRetField *ef, double eps,
                          char *got, size_t got_cap) {
    if (ty->kind == TY_ARRAY && ef && ef->kind == RET_STR) {
        // char[] compared against a string literal (C zero-initialization
        // semantics: bytes past the literal's NUL are expected to be zero).
        const char *actual = buf + base_off;
        const char *expect = ef->val.s ? ef->val.s : "";
        size_t      n      = ty->array_len > 0 ? (size_t)ty->array_len : 0;
        size_t      elen   = strlen(expect);
        bool        ok     = true;
        for (size_t i = 0; i < n; i++) {
            char e = (i < elen) ? expect[i] : '\0';
            if (actual[i] != e) {
                ok = false;
                break;
            }
        }
        sb_appendf(got, got_cap, "\"%.*s\"", (int)n, actual);
        return ef->op == CMP_NE ? !ok : ok;
    }
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION || ty->kind == TY_ARRAY) {
        if (ef && ef->kind != RET_STRUCT) {
            sb_appendf(got, got_cap, "(type mismatch)");
            return false;
        }
        return cmp_ret_aggregate(buf, base_off, ty, ef ? ef->val.sub : NULL,
                                 eps, got, got_cap);
    }
    if (ef && ef->kind == RET_STRUCT) {
        sb_appendf(got, got_cap, "(type mismatch)");
        return false;
    }
    if (ty->kind == TY_PTR && ef && ef->kind == RET_INT && ef->val.i != 0) {
        sb_appendf(got, got_cap, "(only NULL can be asserted for a pointer)");
        return false;
    }
    char field_val[64];
    bool ok = cmp_ret_scalar(buf + base_off, ty, bf, ef, eps, field_val,
                             sizeof(field_val));
    sb_appendf(got, got_cap, "%s", field_val);
    return (ef && ef->op == CMP_NE) ? !ok : ok;
}

// Compares the members of one struct/union type against `expected`,
// appending ".name = value" entries (no wrapping braces) directly into
// got/*first. Used both for the top-level type and, for an anonymous
// struct/union member, recursively with the SAME expected list and *first
// tracking -- an anonymous member's fields live directly in the parent's
// name namespace (C anonymous-member lookup rules), not under a nested
// name of their own.
static bool cmp_ret_struct_body(const char *buf, int base_off, Type *ty,
                                const TestRetField *expected, double eps,
                                char *got, size_t got_cap, bool *first) {
    bool all_eq   = true;
    bool is_union = (ty->kind == TY_UNION);
    for (Member *m = type_agg(ty)->members; m; m = m->next) {
        if (!m->name) {
            // Anonymous struct/union member.
            if (!cmp_ret_struct_body(buf, base_off + m->offset, m->ty, expected,
                                     eps, got, got_cap, first))
                all_eq = false;
            continue;
        }

        // Find the matching expected field (NULL → expect 0, except for a
        // union arm, which is simply not asserted on -- see below).
        const TestRetField *ef = NULL;
        for (const TestRetField *f = expected; f; f = f->next) {
            if (f->name && m->name->len == strlen(f->name) &&
                strncmp(m->name->loc, f->name, m->name->len) == 0) {
                ef = f;
                break;
            }
        }

        // Union arms alias the same storage: an arm not named in the
        // literal is not "expected zero", it's simply unasserted.
        if (is_union && !ef)
            continue;

        if (!*first)
            sb_appendf(got, got_cap, ", ");
        sb_appendf(got, got_cap, ".%.*s = ", (int)m->name->len, m->name->loc);
        if (!cmp_ret_value(buf, base_off + m->offset, m->ty, m, ef, eps, got,
                           got_cap))
            all_eq = false;
        *first = false;
    }
    return all_eq;
}

// Recursively compares a struct/union/array value living at buf+base_off
// against the expected field list, rendering a "{...}" / "[elements]"
// actual-value string into got/got_cap as it goes. Returns whether every
// compared field/element matched.
static bool cmp_ret_aggregate(const char *buf, int base_off, Type *ty,
                              const TestRetField *expected, double eps,
                              char *got, size_t got_cap) {
    if (ty->kind == TY_ARRAY) {
        sb_appendf(got, got_cap, "{");
        Type               *elem_ty   = ty->base;
        int                 elem_size = elem_ty ? elem_ty->size : 0;
        int                 n         = ty->array_len;
        bool                all_eq    = true;
        const TestRetField *cur       = expected;
        for (int i = 0; i < n; i++) {
            if (i > 0)
                sb_appendf(got, got_cap, ", ");
            const TestRetField *ef = cur;
            if (cur)
                cur = cur->next;
            if (elem_ty) {
                if (!cmp_ret_value(buf, base_off + i * elem_size, elem_ty, NULL,
                                   ef, eps, got, got_cap))
                    all_eq = false;
            }
        }
        sb_appendf(got, got_cap, "}");
        return all_eq;
    }

    if (!type_agg(ty)->members) {
        sb_appendf(got, got_cap, "{}");
        return true; // opaque/incomplete type -- nothing to compare
    }

    sb_appendf(got, got_cap, "{");
    bool first  = true;
    bool all_eq = cmp_ret_struct_body(buf, base_off, ty, expected, eps, got,
                                      got_cap, &first);
    sb_appendf(got, got_cap, "}");
    return all_eq;
}

int cc_run_tests(VirtualMachine *vm, Obj *prog, const CcTestOptions *opts) {

    // Reverse setup records to declaration order (built by prepending).
    TestSetupRecord *setups = NULL;
    for (TestSetupRecord *s = vm->compiler.test.test_setups; s; s = s->next) {
        TestSetupRecord *copy = malloc(sizeof(TestSetupRecord));
        *copy                 = *s;
        copy->next            = setups;
        setups                = copy;
    }

    int n_once = 0;
    for (TestSetupRecord *s = setups; s; s = s->next)
        if (!s->is_teardown && s->once)
            n_once++;
    OnceHook *once_hooks = calloc(n_once > 0 ? n_once : 1, sizeof(OnceHook));
    {
        int idx = 0;
        for (TestSetupRecord *s = setups; s; s = s->next)
            if (!s->is_teardown && s->once)
                once_hooks[idx++].hook = s;
    }

    // Reverse test records to run in declaration order (test_fns is built by
    // prepending).
    TestListNode *ordered = NULL;
    for (TestFnRecord *r = vm->compiler.test.test_fns; r; r = r->next) {
        TestListNode *node = malloc(sizeof(TestListNode));
        node->rec          = r;
        node->next         = ordered;
        ordered            = node;
    }

    // Apply filters to build the active list.
    TestListNode  *filtered = NULL;
    TestListNode **tail     = &filtered;
    int            n        = 0;
    for (TestListNode *n2 = ordered; n2; n2 = n2->next) {
        TestFnRecord *r    = n2->rec;
        const char   *disp = test_display_name(r);
        if (opts && opts->suite_filter) {
            if (!suite_matches(r->suite, opts->suite_filter))
                continue;
        }
        if (opts && opts->test_glob) {
            // Match against the display name so name = "..." aliases are
            // filterable.
            if (fnmatch(opts->test_glob, disp, 0) != 0)
                continue;
        }
        TestListNode *node = malloc(sizeof(TestListNode));
        node->rec          = r;
        node->next         = NULL;
        *tail              = node;
        tail               = &node->next;
        n++;
    }

    // --list-tests: enumerate without running.
    if (opts && opts->list_only) {
        printf("# Tests (%d total):\n", n);
        for (TestListNode *n2 = filtered; n2; n2 = n2->next) {
            TestFnRecord *r    = n2->rec;
            const char   *disp = test_display_name(r);
            if (r->suite)
                printf("%-40s [suite: %s]\n", disp, r->suite);
            else
                printf("%s\n", disp);
        }
        for (TestListNode *n2 = ordered, *nx; n2; n2 = nx) {
            nx = n2->next;
            free(n2);
        }
        for (TestListNode *n2 = filtered, *nx; n2; n2 = nx) {
            nx = n2->next;
            free(n2);
        }
        for (TestSetupRecord *s = setups, *nx; s; s = nx) {
            nx = s->next;
            free(s);
        }
        free(once_hooks); // this path bypasses the main run's free() at the
                          // bottom of the function
        return 0;
    }

    // zero collected [[cccc::test]] functions used to exit 0 (TAP's
    // own "1..0" is a legal, vacuously-passing plan) -- silent under casual
    // use, and the shape most likely to indicate a --testing invocation
    // whose test file's declarations never reached the parser (e.g. the
    // multi-TU ordering bug this ticket also fixes). Keyed off the
    // pre-filter vm->compiler.test.test_fns list, not the post-filter count n:
    // a --test=GLOB/--test-suite filter matching nothing is a filter miss,
    // not a broken build, and keeps its existing exit-0 behavior.
    if (!vm->compiler.test.test_fns) {
        fprintf(stderr,
                "error: --testing: no [[cccc::test]] functions found in "
                "any input file\n");
        for (TestListNode *n2 = ordered, *nx; n2; n2 = nx) {
            nx = n2->next;
            free(n2);
        }
        for (TestListNode *n2 = filtered, *nx; n2; n2 = nx) {
            nx = n2->next;
            free(n2);
        }
        for (TestSetupRecord *s = setups, *nx; s; s = nx) {
            nx = s->next;
            free(s);
        }
        free(once_hooks);
        return 1;
    }

    CcTestFormat fmt = opts ? opts->format : TEST_FORMAT_TAP;

    switch (fmt) {
        case TEST_FORMAT_TAP:
            printf("TAP version 13\n");
            printf("1..%d\n", n);
            break;
        case TEST_FORMAT_PLAIN:
            if (n == 0)
                printf("No tests found.\n");
            else
                printf("Running %d test%s...\n", n, n == 1 ? "" : "s");
            break;
        case TEST_FORMAT_JSON:
            printf("[\n");
            break;
    }

    int              passed               = 0;
    int              test_num             = 0;
    int              total_failures       = 0;
    int              total_skipped        = 0;
    int              total_timeouts       = 0;
    int              total_neg_pass       = 0;
    int              total_neg_fail       = 0;
    int              total_neg            = 0;
    const char      *prev_suite           = NULL;
    bool             json_first           = true;
    bool             any_timeout_possible = false;

    CCCCTestRunState run;
    s_run = &run;
    run.owner = pthread_self();

    // Register SIGALRM handler for timeouts (always, since per-test timeouts
    // may be set on individual [[cccc::test]] attributes).
    signal(SIGALRM, handle_alarm);

    // Helper: arm/cancel timer with millisecond precision via setitimer.
    // Called with ms <= 0 to cancel, ms > 0 to arm it, refiring every
    // TIMEOUT_GRACE_MS after the first expiry.
    // Defined here (C89-compatible) so the lambda-like usage reads inline.
    long global_timeout_ms =
        (opts && opts->test_timeout > 0) ? opts->test_timeout * 1000L : 0;
#define SET_TIMEOUT(ms)                                                        \
    do {                                                                       \
        long _t = (ms);                                                        \
        cccc_unwind_cancel();                                                  \
        if (_t > 0) {                                                          \
            struct itimerval _itv;                                             \
            _itv.it_interval.tv_sec  = 0;                                      \
            _itv.it_interval.tv_usec = TIMEOUT_GRACE_MS * 1000;                \
            _itv.it_value.tv_sec     = _t / 1000;                              \
            _itv.it_value.tv_usec    = (_t % 1000) * 1000;                     \
            setitimer(ITIMER_REAL, &_itv, NULL);                               \
        } else {                                                               \
            struct itimerval _zero = {{0, 0}, {0, 0}};                         \
            setitimer(ITIMER_REAL, &_zero, NULL);                              \
        }                                                                      \
    } while (0)

    size_t data_size = (size_t)(vm->data_ptr - vm->data_seg);
    int n_setups = 0;
    for (TestSetupRecord *s = setups; s; s = s->next)
        n_setups++;
    OnceTeardown *once_teardowns = calloc(n_setups + 1, sizeof(OnceTeardown));
    OnceHooks once = {.vm        = vm,
                      .prog      = prog,
                      .fmt       = fmt,
                      .hooks     = once_hooks,
                      .n         = n_once,
                      .teardowns = once_teardowns,
                      .data_size = data_size,
                      .tls_size  = vm->tls_template_size};
    char *base_snap = once.base_snap = once.cur_snap = new_snap(&once);
    take_snap(&once, base_snap);
    for (TestSetupRecord *s = setups; s; s = s->next)
        if (s->is_teardown && s->once)
            once_teardowns[once.n_teardowns++].hook = s;
    // Outside a test, threads belong to the hooks (end_hook_threads).
    unsigned hook_epoch = vm->thread_epoch = UINT_MAX;

    // Per-test flags: capture the base compiled config. Safety
    // and warning flags are baked into codegen, so any test that requests a
    // different config triggers a lazy recompile.
    uint32_t base_vm_flags        = vm->flags;
    uint64_t base_warnings        = vm->compiler.warnings;
    uint64_t base_warn_errs       = vm->compiler.warning_errors;
    bool     base_warn_ae         = vm->warnings_as_errors;
    int      base_ffi_allow_count = vm->ffi_allow_count;
    uint32_t cur_vm_flags         = base_vm_flags;
    uint64_t cur_warnings         = base_warnings;
    uint64_t cur_warn_errs        = base_warn_errs;
    bool     cur_warn_ae          = base_warn_ae;
    int      cur_ffi_allow_count  = base_ffi_allow_count;

    bool     stop_early           = false;
    OnceHook *reopen = calloc(n_once > 0 ? n_once : 1, sizeof(OnceHook));
    for (TestListNode *n2 = filtered; n2 && !stop_early; n2 = n2->next) {
        TestFnRecord *r = n2->rec;
        test_num++;
        const char *disp      = test_display_name(r);
        const char *cur_suite = r->suite;

        once_leave(&once, cur_suite, false);

        // Suite-change header (purely cosmetic; hook lifecycle is now
        // streaming).
        bool suite_changed = (cur_suite != prev_suite) &&
                             (cur_suite == NULL || prev_suite == NULL ||
                              strcmp(cur_suite, prev_suite) != 0);
        if (suite_changed) {
            if (fmt == TEST_FORMAT_TAP) {
                if (cur_suite)
                    printf("# Suite: %s\n", cur_suite);
                else
                    printf("# Suite: (none)\n");
            } else if (fmt == TEST_FORMAT_PLAIN) {
                printf("── %s ──\n", cur_suite ? cur_suite : "(no suite)");
            }
            prev_suite = cur_suite;
        }

        if (r->error_pat || r->expect_compile_error) {
            if (r->neg_passed == 1) {
                emit_test_result(fmt, disp, cur_suite, "neg_pass", NULL,
                                 &json_first, test_num);
                passed++;
                total_neg_pass++;
                total_neg++;
            } else {
                const char *reason = (r->neg_passed == 0)
                                         ? "expected compilation error but "
                                           "code compiled successfully"
                                         : r->neg_actual;
                emit_test_result(fmt, disp, cur_suite, "neg_fail", reason,
                                 &json_first, test_num);
                total_neg_fail++;
                total_neg++;
                if (opts && opts->fail_fast)
                    stop_early = true;
            }
            continue;
        }

        // --- Lazy recompile for per-test flags ---
        // flags= on the test attribute may specify a different codegen config
        // (VM runtime options, warning flags).  Since those are
        // baked in at cc_compile() time, we recompile the whole program
        // whenever the required config differs from what is currently
        // compiled. Adjacent tests sharing the same flags share one compile;
        // the unflagged base-config compile is also reused across consecutive
        // unflagged tests.
#ifdef _POSIX_VERSION
        char *captured_compile_stderr = NULL;
#endif
        int n_reopen = 0; // once-hooks to set up again, in `reopen`
        {
            uint32_t req_flags;
            uint64_t req_warnings;
            uint64_t req_warn_errs;
            bool     req_warn_ae;

            bool     has_any_flags = r->test_flags_mask || r->test_warn_mask ||
                                     r->test_warn_errors_mask ||
                                     r->test_warn_as_errors_set ||
                                     r->test_ffi_allow_count > 0;

            if (has_any_flags) {
                req_flags =
                    (base_vm_flags & ~r->test_flags_mask) | r->test_flags_or;
                req_warnings =
                    (base_warnings & ~r->test_warn_mask) | r->test_warn_or;
                req_warn_errs = (base_warn_errs & ~r->test_warn_errors_mask) |
                                r->test_warn_errors_or;
                req_warn_ae   = r->test_warn_as_errors_set
                                    ? r->test_warn_as_errors
                                    : base_warn_ae;
            } else {
                req_flags     = base_vm_flags;
                req_warnings  = base_warnings;
                req_warn_errs = base_warn_errs;
                req_warn_ae   = base_warn_ae;
            }

            // Determine whether the per-test ffi-allow list differs from
            // current.
            int  req_ffi_allow_count = r->test_ffi_allow_count;
            bool ffi_allow_changed =
                (req_ffi_allow_count !=
                 cur_ffi_allow_count - base_ffi_allow_count);
            if (!ffi_allow_changed && req_ffi_allow_count > 0) {
                for (int i = 0; i < req_ffi_allow_count && !ffi_allow_changed;
                     i++) {
                    if (strcmp(r->test_ffi_allow[i],
                               vm->ffi_allow_list[base_ffi_allow_count + i]) !=
                        0)
                        ffi_allow_changed = true;
                }
            }

            bool needs_recompile =
                (req_flags != cur_vm_flags) || (req_warnings != cur_warnings) ||
                (req_warn_errs != cur_warn_errs) ||
                (req_warn_ae != cur_warn_ae) || ffi_allow_changed;

            if (needs_recompile) {
                // What once-hooks set up may point into the old bytecode, so
                // they run again around the recompile.
                n_reopen = 0;
                for (int i = 0; i < n_once; i++)
                    if (once_hooks[i].open)
                        reopen[n_reopen++] = once_hooks[i];
                once_leave(&once, NULL, true);
                end_hook_threads(vm);
                hook_epoch = vm->thread_epoch;
                if (once.cur_snap != base_snap) {
                    free(once.cur_snap);
                    once.cur_snap = base_snap;
                }
                // Zero-clear and reset the data segment so gen() re-emits all
                // globals from scratch (avoids stale bytes for zero-init
                // globals).
                memset(vm->data_seg, 0, data_size);
                vm->data_ptr = vm->data_seg;

                vm->flags    = req_flags;
                vm->ffi_errors_fatal =
                    (req_flags & CCCC_FFI_ERRORS_FATAL) ? 1 : 0;
                vm->compiler.warnings       = req_warnings;
                vm->compiler.warning_errors = req_warn_errs;
                vm->warnings_as_errors      = req_warn_ae;
                // Apply per-test ffi-allow: truncate to base then add new
                // entries.
                if (ffi_allow_changed) {
                    for (int i = base_ffi_allow_count; i < vm->ffi_allow_count;
                         i++)
                        free(vm->ffi_allow_list[i]);
                    vm->ffi_allow_count = base_ffi_allow_count;
                    for (int i = 0; i < req_ffi_allow_count; i++)
                        cc_ffi_allow(vm, r->test_ffi_allow[i]);
                    cur_ffi_allow_count =
                        base_ffi_allow_count + req_ffi_allow_count;
                }

                // Capture compile-time stderr when the test asserts on it
                //. This covers warnings/errors emitted by cc_compile
                // during the recompile, which happen before the runtime
                // fd-redirect below. Do NOT redirect here for exit_code= tests
                // — those use a fork path that comes later and must not inherit
                // a hijacked stderr.
#ifdef _POSIX_VERSION
                bool needs_compile_capture =
                    (r->expect_stderr || r->reject_stderr) &&
                    r->expect_exit_code < 0;
                int saved_compile_err = -1;
                int compile_cap       = -1;
                if (needs_compile_capture) {
                    compile_cap = capture_open();
                    if (compile_cap >= 0) {
                        saved_compile_err = dup(STDERR_FILENO);
                        fflush(stderr);
                        dup2(compile_cap, STDERR_FILENO);
                    } else {
                        needs_compile_capture = false;
                    }
                }
#endif
                cc_compile(vm, prog);
#ifdef _POSIX_VERSION
                if (needs_compile_capture) {
                    fflush(stderr);
                    if (saved_compile_err >= 0) {
                        dup2(saved_compile_err, STDERR_FILENO);
                        close(saved_compile_err);
                    }
                    captured_compile_stderr = capture_read(compile_cap);
                }
#endif

                // Refresh the base snapshot from the newly initialised state.
                take_snap(&once, base_snap);

                cur_vm_flags  = req_flags;
                cur_warnings  = req_warnings;
                cur_warn_errs = req_warn_errs;
                cur_warn_ae   = req_warn_ae;
            }
        }

        char hook_fail[512] = {0};
        bool hooks_ok       = true;
        for (int done = 0; done < n_reopen && hooks_ok; done++) {
            int next = -1;
            for (int i = 0; i < n_reopen; i++)
                if (reopen[i].open &&
                    (next < 0 || reopen[i].order < reopen[next].order))
                    next = i;
            reopen[next].open = false;
            for (int i = 0; i < n_once && hooks_ok; i++)
                if (once_hooks[i].hook == reopen[next].hook)
                    hooks_ok = once_open(&once, &once_hooks[i], hook_fail);
        }
        hooks_ok = hooks_ok && once_open_for(&once, cur_suite, disp, hook_fail);
        if (!hooks_ok) {
#ifdef _POSIX_VERSION
            free(captured_compile_stderr);
#endif
            emit_test_result(fmt, disp, cur_suite, "fail", hook_fail,
                             &json_first, test_num);
            total_failures++;
            if (opts && opts->fail_fast)
                stop_early = true;
            continue;
        }

#ifdef _POSIX_VERSION
        if (r->expect_exit_code >= 0) {
            Obj *fn = find_fn(prog, r->name);
            if (!fn) {
                emit_test_result(fmt, disp, cur_suite, "skip", NULL,
                                 &json_first, test_num);
                total_skipped++;
                continue;
            }

            once_restore_data(&once);
            char setup_fail[512] = {0};
            if (!run_hooks_guarded(vm, prog, setups, false, cur_suite,
                                   disp, setup_fail)) {
                run_hooks_guarded(vm, prog, setups, true, cur_suite,
                                  disp, NULL);
                emit_test_result(fmt, disp, cur_suite, "fail", setup_fail,
                                 &json_first, test_num);
                total_failures++;
                if (opts && opts->fail_fast)
                    stop_early = true;
                continue;
            }

            fflush(stdout);
            fflush(stderr);
            s_alarm_fired = 0;

            // The child reports a failed Assert through this pipe.
            int fail_pipe[2];
            if (pipe(fail_pipe) != 0)
                fail_pipe[0] = fail_pipe[1] = -1;

            pid_t pid = fork();
            if (pid == 0) {
                signal(SIGALRM, SIG_DFL);
                s_fork_child_pid = 0;
                if (fail_pipe[0] >= 0)
                    close(fail_pipe[0]);
                // Own guard: the parent's run state is not a valid jump target
                // here, and a longjmp into it would resume the harness loop.
                CCCCTestRunState child = {0};
                child.owner            = pthread_self();
                s_run                  = &child;
                int rc                 = 0;
                if (setjmp(child.jmp) == 0)
                    rc = cc_run_at(vm, (Pc)obj_fn(fn)->code_addr, 0, NULL);
                if (child.failed) {
                    if (fail_pipe[1] >= 0)
                        (void)!write(fail_pipe[1], child.fail_msg,
                                     strlen(child.fail_msg));
                    _exit(1);
                }
                _exit((unsigned char)rc); /* -1 (VM error) → 255, matching
                                             non-testing exit convention */
            }

            if (fail_pipe[1] >= 0)
                close(fail_pipe[1]);
            s_fork_child_pid = pid;
            long effective_ms =
                r->timeout_ms > 0 ? r->timeout_ms : global_timeout_ms;
            SET_TIMEOUT(effective_ms);
            if (effective_ms > 0)
                any_timeout_possible = true;

            int   wstatus = 0;
            pid_t waited;
            // Spelt out rather than cc_wait_resume() because the timeout is
            // reported from an interrupted wait: the alarm handler kills the
            // child, so EINTR with s_alarm_fired set must stop the retry.
            for (;;) {
                waited = waitpid(pid, &wstatus, WUNTRACED);
                if (waited > 0 && WIFSTOPPED(wstatus)) {
                    kill(waited, SIGCONT); // see wait_stop.h
                    continue;
                }
                if (waited < 0 && errno == EINTR && !s_alarm_fired)
                    continue;
                break;
            }

            SET_TIMEOUT(0);
            s_fork_child_pid    = 0;

            char child_fail[512] = {0};
            if (fail_pipe[0] >= 0) {
                if (read(fail_pipe[0], child_fail, sizeof(child_fail) - 1) < 0)
                    child_fail[0] = '\0';
                close(fail_pipe[0]);
            }

            bool fork_timed_out = (waited < 0 && s_alarm_fired);
            if (fork_timed_out) {
                cc_wait_resume(pid, NULL, 0);
                emit_test_result(fmt, disp, cur_suite, "timeout", NULL,
                                 &json_first, test_num);
                total_timeouts++;
                if (opts && opts->fail_fast)
                    stop_early = true;
            } else {
                int actual_code = -1;
                if (WIFEXITED(wstatus))
                    actual_code = WEXITSTATUS(wstatus);
                else if (WIFSIGNALED(wstatus))
                    actual_code = 128 + WTERMSIG(wstatus);

                char td_fail[512] = {0};
                bool td_ok = run_hooks_guarded(vm, prog, setups, true, cur_suite, disp, td_fail);

                char code_fail[128];
                const char *fail = NULL;
                if (child_fail[0]) {
                    fail = child_fail;
                } else if (actual_code != r->expect_exit_code) {
                    snprintf(code_fail, sizeof(code_fail),
                             "expected exit_code %d, got %d",
                             r->expect_exit_code, actual_code);
                    fail = code_fail;
                } else if (!td_ok) {
                    fail = td_fail;
                }

                if (!fail) {
                    emit_test_result(fmt, disp, cur_suite, "pass", NULL,
                                     &json_first, test_num);
                    passed++;
                } else {
                    emit_test_result(fmt, disp, cur_suite, "fail", fail,
                                     &json_first, test_num);
                    total_failures++;
                    if (opts && opts->fail_fast)
                        stop_early = true;
                }
            }
            continue;
        }
#else
        if (r->expect_exit_code >= 0) {
            emit_test_result(fmt, disp, cur_suite, "skip",
                             "exit_code= requires POSIX fork", &json_first,
                             test_num);
            total_skipped++;
            continue;
        }
#endif

        Obj *fn = find_fn(prog, r->name);
        if (!fn) {
            emit_test_result(fmt, disp, cur_suite, "skip", NULL, &json_first,
                             test_num);
            total_skipped++;
            if (opts && opts->fail_fast)
                stop_early = true;
            continue;
        }

        once_restore_data(&once);

        run.failed        = 0;
        run.timed_out     = 0;
        run.fail_msg[0]   = '\0';
        s_alarm_fired     = 0;
        int64_t ret_int   = 0;
        double  ret_float = 0.0;

        // For RET_STRUCT: the run copies the struct here.
        char *ret_struct_buf  = NULL;
        int   ret_struct_size = 0;
        if (r->ret_kind == RET_STRUCT && fn->ty && fn->ty->return_ty &&
            fn->ty->return_ty->size > 0) {
            ret_struct_size = fn->ty->return_ty->size;
            ret_struct_buf  = calloc(1, ret_struct_size);
        }

        // Per-test timeout: individual timeout_ms overrides the global value.
        long effective_ms =
            r->timeout_ms > 0 ? r->timeout_ms : global_timeout_ms;
        SET_TIMEOUT(effective_ms);
        if (effective_ms > 0)
            any_timeout_possible = true;

        // Per-test stdout/stderr capture. Redirect fds to pipes before
        // setjmp so the captured span covers setup hooks + the test function.
        // Not supported for exit_code= tests (handled above via fork).
#ifdef _POSIX_VERSION
        bool needs_capture = r->expect_stdout || r->reject_stdout ||
                             r->expect_stderr || r->reject_stderr;
        int  saved_stdout = -1, saved_stderr = -1;
        int   cap_out = -1, cap_err = -1;
        char *captured_stdout = NULL, *captured_stderr = NULL;
        if (needs_capture) {
            cap_out = capture_open();
            cap_err = capture_open();
            if (cap_out >= 0 && cap_err >= 0) {
                saved_stdout = dup(STDOUT_FILENO);
                saved_stderr = dup(STDERR_FILENO);
                fflush(stdout);
                fflush(stderr);
                dup2(cap_out, STDOUT_FILENO);
                dup2(cap_err, STDERR_FILENO);
            } else {
                if (cap_out >= 0)
                    close(cap_out);
                if (cap_err >= 0)
                    close(cap_err);
                cap_out = cap_err = -1;
                needs_capture     = false;
            }
        }
#endif

        CcUnwindPoint unwind;
        cccc_unwind_point_save(vm, &unwind);
        vm->thread_epoch = (unsigned)test_num;
        run.vm           = vm;
        run.epoch        = (unsigned)test_num;
        int jval         = setjmp(run.jmp);
        if (jval != 0)
            cccc_unwind_point_restore(vm, &unwind);
        if (jval == 0) {
            run_hooks(vm, prog, setups, false, cur_suite, disp);
            CcRunResult result = {.struct_out  = ret_struct_buf,
                                  .struct_size = ret_struct_size};
            cc_run_at_result(vm, (Pc)obj_fn(fn)->code_addr, 0, NULL, &result);
            char fault_msg[512];
            if (test_took_runtime_fault(&result, fault_msg, sizeof(fault_msg))) {
                run.failed = 1;
                snprintf(run.fail_msg, sizeof(run.fail_msg), "%s", fault_msg);
            }
            ret_int   = result.ival;
            ret_float = result.fval;
        } else if (jval == 2) {
            run.timed_out = 1;
        }

        SET_TIMEOUT(0);

        // Before teardown hooks, whose cc_run_at would wait on a spinning
        // worker, and before the next test recompiles under a live one.
        int blocked_threads = abandon_threads(vm, (unsigned)test_num, NULL);

        // Restore stdout/stderr and drain captured output.
#ifdef _POSIX_VERSION
        if (needs_capture) {
            fflush(stdout);
            fflush(stderr);
            if (saved_stdout >= 0) {
                dup2(saved_stdout, STDOUT_FILENO);
                close(saved_stdout);
            }
            if (saved_stderr >= 0) {
                dup2(saved_stderr, STDERR_FILENO);
                close(saved_stderr);
            }
            captured_stdout = capture_read(cap_out);
            captured_stderr = capture_read(cap_err);
        }
        // Prepend compile-phase stderr so pattern checks see both
        // phases.
        if (captured_compile_stderr && captured_compile_stderr[0]) {
            size_t      clen   = strlen(captured_compile_stderr);
            const char *rpart  = captured_stderr ? captured_stderr : "";
            size_t      rlen   = strlen(rpart);
            char       *merged = malloc(clen + rlen + 1);
            memcpy(merged, captured_compile_stderr, clen);
            memcpy(merged + clen, rpart, rlen + 1);
            free(captured_stderr);
            captured_stderr = merged;
        }
        free(captured_compile_stderr);
        captured_compile_stderr = NULL;
#endif

        if (!run.timed_out) {
            char td_fail[512] = {0};
            bool td_ok        = run_hooks_guarded(vm, prog, setups, true, cur_suite, disp, td_fail);
            if (!td_ok && !run.failed) {
                run.failed = 1;
                strncpy(run.fail_msg, td_fail, sizeof(run.fail_msg) - 1);
            }
            if (!run.failed && r->ret_kind != RET_NONE) {
                bool ret_ok = false;
                switch (r->ret_kind) {
                    case RET_INT:
                        ret_ok = apply_cmp_op_i64(r->ret_op, ret_int,
                                                  r->ret_expect.ret_int);
                        if (!ret_ok)
                            snprintf(run.fail_msg, sizeof(run.fail_msg),
                                     "expected return value %s %" PRId64
                                     ", got %" PRId64,
                                     cmp_op_str(r->ret_op),
                                     r->ret_expect.ret_int, ret_int);
                        break;
                    case RET_FLOAT: {
                        double eps =
                            (r->ret_epsilon > 0.0) ? r->ret_epsilon : 1e-9;
                        ret_ok = apply_cmp_op_f64(r->ret_op, ret_float,
                                                  r->ret_expect.ret_float, eps);
                        if (!ret_ok)
                            snprintf(run.fail_msg, sizeof(run.fail_msg),
                                     "expected return value %s %g, got %g",
                                     cmp_op_str(r->ret_op),
                                     r->ret_expect.ret_float, ret_float);
                        break;
                    }
                    case RET_STR: {
                        char       *got = (char *)(intptr_t)ret_int;
                        const char *exp = r->ret_expect.ret_str;
                        int cmp = (got && exp) ? strcmp(got, exp)
                                               : (got ? 1 : (exp ? -1 : 0));
                        ret_ok  = apply_cmp_op_i64(r->ret_op, (int64_t)cmp, 0);
                        if (!ret_ok)
                            snprintf(
                                run.fail_msg, sizeof(run.fail_msg),
                                "expected return string %s \"%s\", got \"%s\"",
                                cmp_op_str(r->ret_op), exp ? exp : "(null)",
                                got ? got : "(null)");
                        break;
                    }
                    case RET_STRUCT: {
                        if (ret_fields_pending(r->ret_expect.ret_fields)) {
                            snprintf(run.fail_msg, sizeof(run.fail_msg),
                                     "return= operand was not resolved");
                            break;
                        }
                        Type *st = (fn->ty && fn->ty->return_ty)
                                       ? fn->ty->return_ty
                                       : NULL;
                        if (!ret_struct_buf || !st || !type_agg(st)->members) {
                            ret_ok = true; // can't compare; skip silently
                            break;
                        }
                        // Build failure "got" string and compare field-by-field
                        // (recursively -- see cmp_ret_aggregate).
                        // For != the whole struct must differ (all-equal →
                        // mismatch).
                        char   got_str[512] = {0};
                        double eps =
                            (r->ret_epsilon > 0.0) ? r->ret_epsilon : 1e-9;
                        bool all_eq = cmp_ret_aggregate(
                            ret_struct_buf, 0, st, r->ret_expect.ret_fields,
                            eps, got_str, sizeof(got_str));

                        // For = : all fields must be equal.
                        // For !=: at least one field must differ (not all
                        // equal).
                        if (r->ret_op == CMP_EQ)
                            ret_ok = all_eq;
                        else // CMP_NE
                            ret_ok = !all_eq;

                        if (!ret_ok)
                            snprintf(run.fail_msg, sizeof(run.fail_msg),
                                     "expected return value %s %s, got %s",
                                     cmp_op_str(r->ret_op),
                                     r->ret_struct_text ? r->ret_struct_text
                                                        : "(struct)",
                                     got_str);
                        break;
                    }
                    case RET_PENDING:
                    default:
                        ret_ok = false;
                        snprintf(run.fail_msg, sizeof(run.fail_msg),
                                 "return= operand was not resolved");
                        break;
                }
                if (!ret_ok)
                    run.failed = 1;
            }
        }

        free(ret_struct_buf);

        // Per-test output pattern checks.
#ifdef _POSIX_VERSION
        if (!run.timed_out && needs_capture && !run.failed) {
            if (!check_output_pattern(r->expect_stderr, captured_stderr, false,
                                      "expected stderr to match", run.fail_msg))
                run.failed = 1;
            else if (!check_output_pattern(r->reject_stderr, captured_stderr,
                                           true, "expected stderr not to match",
                                           run.fail_msg))
                run.failed = 1;
            else if (!check_output_pattern(r->expect_stdout, captured_stdout,
                                           false, "expected stdout to match",
                                           run.fail_msg))
                run.failed = 1;
            else if (!check_output_pattern(r->reject_stdout, captured_stdout,
                                           true, "expected stdout not to match",
                                           run.fail_msg))
                run.failed = 1;
        }
        free(captured_stdout);
        free(captured_stderr);
#endif

        vm->thread_epoch = hook_epoch;
        if (blocked_threads)
            fprintf(stderr,
                    "# test %d: %d guest thread(s) still blocked; they end "
                    "when they wake\n",
                    test_num, blocked_threads);

        if (run.timed_out) {
            emit_test_result(fmt, disp, cur_suite, "timeout", NULL, &json_first,
                             test_num);
            total_timeouts++;
            if (opts && opts->fail_fast)
                stop_early = true;
        } else if (!run.failed) {
            emit_test_result(fmt, disp, cur_suite, "pass", NULL, &json_first,
                             test_num);
            passed++;
        } else {
            const char *msg = run.fail_msg[0] ? run.fail_msg : "unknown error";
            emit_test_result(fmt, disp, cur_suite, "fail", msg, &json_first,
                             test_num);
            total_failures++;
            if (opts && opts->fail_fast)
                stop_early = true;
        }
    }

    // Both a normal end of run and stop_early.
    once_leave(&once, NULL, true);

    switch (fmt) {
        case TEST_FORMAT_TAP:
            break;
        case TEST_FORMAT_PLAIN:
            if (n > 0)
                printf("\n");
            printf("=======================\n");
            printf("Test Results Summary\n");
            printf("=======================\n");
            printf("Total:          %d\n", n);
            printf("Passed:         %d\n", passed);
            if (total_neg > 0)
                printf(
                    "Negative tests: %d (correctly rejected: %d, failed: %d)\n",
                    total_neg, total_neg_pass, total_neg_fail);
            if (total_failures > 0)
                printf("Failed:         %d\n", total_failures);
            if (total_skipped > 0)
                printf("Skipped:        %d\n", total_skipped);
            if (total_timeouts > 0)
                printf("Timed out:      %d\n", total_timeouts);
            break;
        case TEST_FORMAT_JSON:
            printf("\n]\n");
            break;
    }

    // Restore the base compiled config if the last test used a per-test one.
    if (cur_vm_flags != base_vm_flags ||
        cur_ffi_allow_count != base_ffi_allow_count) {
        end_hook_threads(vm);
        // Restore per-test ffi-allow list to base state first.
        for (int i = base_ffi_allow_count; i < vm->ffi_allow_count; i++)
            free(vm->ffi_allow_list[i]);
        vm->ffi_allow_count = base_ffi_allow_count;
        memset(vm->data_seg, 0, data_size);
        vm->data_ptr         = vm->data_seg;
        vm->flags            = base_vm_flags;
        vm->ffi_errors_fatal = (base_vm_flags & CCCC_FFI_ERRORS_FATAL) ? 1 : 0;
        cc_compile(vm, prog);
    }

    if (once.cur_snap != base_snap)
        free(once.cur_snap);
    free(base_snap);
    free(once_hooks);
    free(reopen);
    free(once_teardowns);
    vm->thread_epoch = 0;

    if (any_timeout_possible)
        signal(SIGALRM, SIG_DFL);

    s_run = NULL;

    for (TestListNode *n2 = ordered, *nx; n2; n2 = nx) {
        nx = n2->next;
        free(n2);
    }
    for (TestListNode *n2 = filtered, *nx; n2; n2 = nx) {
        nx = n2->next;
        free(n2);
    }
    for (TestSetupRecord *s = setups, *nx; s; s = nx) {
        nx = s->next;
        free(s);
    }

#undef SET_TIMEOUT
    return (passed == n) ? 0 : 1;
}
