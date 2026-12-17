// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) test
// Consolidated suite: deep expressions, multi-VM isolation, parameter frame
// layouts (plain and with stack canaries), thread safety runtime diagnostics,
// large frames

#include <threads.h>
#include <setjmp.h>

// [from test_deep_nested_expr_587]
// Regression test for ticket #587: deeply nested / right-leaning binary
// expression trees exhausted the fixed temp-register pool (11 regs, T0-T10).
// Ticket #295 fixed only the left spine; the right spine still grew O(depth)
// live temps. The codegen now spills the LHS to the stack under register
// pressure, bounding peak register use regardless of tree shape.

static int one(void) {
    return 1;
}

// [from test_multi_vm_isolation]
// Test that multiple CCCC instances have isolated state
// This verifies the fix for global static variables moved to CCCC struct

// [from test_frame_params_float]
// float/double params (the float_param_mask spill branch in ENT3).

static double fadd(double a, double b) {
    return a + b;
}

// Mixed int + float params with a local.

static float mix(int n, float f) {
    float local = (float)n + f;
    return local * 2.0f;
}

// [from test_frame_params_many_params]
// More than 8 params exercises the stack-passed-arg branch in ENT3
// (bp[2 + (i-8)]).

static int sum10(int a, int b, int c, int d, int e, int f, int g, int h, int i,
                 int j) {
    return a + b + c + d + e + f + g + h + i + j;
}

// [from test_frame_params_params]
// Functions with parameters spill them from bp[-1] downward.

static int add(int a, int b) {
    return a + b;
}

// Multiple int params plus a local variable.

static int weighted(int a, int b, int c) {
    int local = a * 2;
    return local + b - c;
}

// [from test_frame_params_threads]
// Each thread runs functions with parameters; the frame layout must hold per
// thread without corrupting params/locals.

static int _frame_params_threads_add(int a, int b) {
    int local = a;
    return local + b;
}

static int worker(void *arg) {
    int n = (int)(long long)arg;
    // Exercise a few param-carrying calls inside the thread.
    long long acc = 0;
    for (int i = 0; i < 100; i++)
        acc += _frame_params_threads_add(n, i);
    return (int)acc;
}

#pragma cccc suite begin "stack_threads"

// test_deep_nested_expr_587
[[cccc::test(return = 42)]]
int test_deep_nested_expr_587(void) {
    // Right-nested int addition, depth 40 (well past the old limit of 11).
    // 0 + 1 + 1 + ... (40 ones) = 40
    int ri =
        (1 +
         (1 +
          (1 +
           (1 +
            (1 +
             (1 +
              (1 +
               (1 +
                (1 +
                 (1 +
                  (1 +
                   (1 +
                    (1 +
                     (1 +
                      (1 +
                       (1 +
                        (1 +
                         (1 +
                          (1 +
                           (1 +
                            (1 +
                             (1 +
                              (1 +
                               (1 +
                                (1 +
                                 (1 +
                                  (1 +
                                   (1 +
                                    (1 +
                                     (1 +
                                      (1 +
                                       (1 +
                                        (1 +
                                         (1 +
                                          (1 +
                                           (1 +
                                            (1 +
                                             (1 +
                                              (1 +
                                               (1 +
                                                0))))))))))))))))))))))))))))))))))))))));
    if (ri != 40)
        return 1;

    // Right-nested subtraction with distinct operands — verifies that the
    // spill path preserves operand order for non-commutative ops.
    // 9-(8-(7-(6-(5-(4-(3-(2-(1-0)))))))) = 5
    int rs = (9 - (8 - (7 - (6 - (5 - (4 - (3 - (2 - (1 - 0)))))))));
    if (rs != 5)
        return 2;

    // Deep right-nested chain with a function call as the innermost operand —
    // exercises the spill path together with call-clobbered temp registers.
    // 0 + 1*15 + one() = 16
    int rc =
        (1 +
         (1 +
          (1 +
           (1 +
            (1 +
             (1 +
              (1 + (1 + (1 + (1 + (1 + (1 + (1 + (1 + (1 + one())))))))))))))));
    if (rc != 16)
        return 3;

    // Deep right-nested multiplication / division / unsigned comparison —
    // exercises the spill path for non-add opcodes (rd aliases the RHS
    // operand). 1*1*...*6 = 6 ; 1/1/.../1 = 1.
    int rm =
        (1 *
         (1 *
          (1 *
           (1 *
            (1 *
             (1 *
              (1 *
               (1 *
                (1 *
                 (1 *
                  (1 *
                   (1 *
                    (1 *
                     (1 * (1 * (1 * (1 * (1 * (1 * (1 * 6))))))))))))))))))));
    if (rm != 6)
        return 5;
    int rd2 =
        (1 /
         (1 /
          (1 /
           (1 /
            (1 /
             (1 /
              (1 /
               (1 /
                (1 /
                 (1 /
                  (1 /
                   (1 /
                    (1 /
                     (1 / (1 / (1 / (1 / (1 / (1 / (1 / 1))))))))))))))))))));
    if (rd2 != 1)
        return 6;
    // Right-nested unsigned compares collapse to 0 here; checks U-compare
    // opcode selection on the spill path.
    unsigned ru =
        (1u <
         (1u <
          (1u <
           (1u <
            (1u <
             (1u <
              (1u <
               (1u <
                (1u <
                 (1u <
                  (1u <
                   (1u <
                    (1u <
                     (1u <
                      (1u <
                       (1u < (1u < (1u < (1u < (1u < 2u))))))))))))))))))));
    if (ru != 0u)
        return 7;

    // Right-nested float addition, depth 40 — exercises the float spill path
    // (FR2R/R2FR bit moves around PSH3/POP3).
    float rf =
        (1.0f +
         (1.0f +
          (1.0f +
           (1.0f +
            (1.0f +
             (1.0f +
              (1.0f +
               (1.0f +
                (1.0f +
                 (1.0f +
                  (1.0f +
                   (1.0f +
                    (1.0f +
                     (1.0f +
                      (1.0f +
                       (1.0f +
                        (1.0f +
                         (1.0f +
                          (1.0f +
                           (1.0f +
                            (1.0f +
                             (1.0f +
                              (1.0f +
                               (1.0f +
                                (1.0f +
                                 (1.0f +
                                  (1.0f +
                                   (1.0f +
                                    (1.0f +
                                     (1.0f +
                                      (1.0f +
                                       (1.0f +
                                        (1.0f +
                                         (1.0f +
                                          (1.0f +
                                           (1.0f +
                                            (1.0f +
                                             (1.0f +
                                              (1.0f +
                                               (1.0f +
                                                0.0f))))))))))))))))))))))))))))))))))))))));
    if ((int)rf != 40)
        return 4;

    return 42;
}

// test_multi_vm_isolation
[[cccc::test(return = 42)]]
int test_multi_vm_isolation(void) {
    // Test 1: __COUNTER__ isolation
    // Each compilation should have its own counter starting from 0
    int c1 = __COUNTER__; // Should be 0
    int c2 = __COUNTER__; // Should be 1
    int c3 = __COUNTER__; // Should be 2

    if (c1 != 0)
        return 1;
    if (c2 != 1)
        return 2;
    if (c3 != 2)
        return 3;

    // Test 2: Anonymous globals (uses unique_name_counter)
    // String literals create anonymous global variables with unique names
    char *s1 = "hello";
    char *s2 = "world";
    char *s3 = "test";

    // They should all be different pointers
    if (s1 == s2)
        return 4;
    if (s2 == s3)
        return 5;
    if (s1 == s3)
        return 6;

    // Success
    return 42;
}

// test_frame_params_float
[[cccc::test(return = 42)]]
int test_frame_params_float(void) {
    if (fadd(20.5, 21.5) != 42.0)
        return 1;
    if (mix(10, 1.0f) != 22.0f) // (10 + 1) * 2
        return 2;
    return 42;
}

// test_frame_params_many_params
[[cccc::test(return = 42)]]
int test_frame_params_many_params(void) {
    // 1+2+...+10 = 55
    if (sum10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) != 55)
        return 1;
    return 42;
}

// test_frame_params_params
[[cccc::test(return = 42)]]
int test_frame_params_params(void) {
    if (add(20, 22) != 42)
        return 1;
    if (weighted(10, 5, 7) != 18) // 20 + 5 - 7
        return 2;
    return 42;
}

// test_frame_params_threads
[[cccc::test(return = 42)]]
int test_frame_params_threads(void) {
    thrd_t a, b;
    if (thrd_create(&a, worker, (void *)(long long)10) != thrd_success)
        return 1;
    if (thrd_create(&b, worker, (void *)(long long)20) != thrd_success)
        return 2;
    int ra = 0, rb = 0;
    thrd_join(a, &ra);
    thrd_join(b, &rb);
    // worker(n) = sum_{i=0..99}(n + i) = 100*n + 4950
    if (ra != 100 * 10 + 4950)
        return 3;
    if (rb != 100 * 20 + 4950)
        return 4;
    // And a param-carrying call on the main thread too.
    if (_frame_params_threads_add(20, 22) != 42)
        return 5;
    return 42;
}

// The same four layouts with a canary slot at the bottom of every frame:
// parameters and locals shift down one slot.

// test_stack_canary_float
[[cccc::test(return = 42, flags = "--safety=stack-canaries")]]
int test_stack_canary_float(void) {
    if (fadd(20.5, 21.5) != 42.0)
        return 1;
    if (mix(10, 1.0f) != 22.0f)
        return 2;
    return 42;
}

// test_stack_canary_many_params
[[cccc::test(return = 42, flags = "--safety=stack-canaries")]]
int test_stack_canary_many_params(void) {
    if (sum10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10) != 55)
        return 1;
    return 42;
}

// test_stack_canary_params
[[cccc::test(return = 42, flags = "--safety=stack-canaries")]]
int test_stack_canary_params(void) {
    if (add(20, 22) != 42)
        return 1;
    if (weighted(10, 5, 7) != 18)
        return 2;
    return 42;
}

// test_stack_canary_threads
[[cccc::test(return = 42, flags = "--safety=stack-canaries")]]
int test_stack_canary_threads(void) {
    thrd_t a, b;
    if (thrd_create(&a, worker, (void *)(long long)10) != thrd_success)
        return 1;
    if (thrd_create(&b, worker, (void *)(long long)20) != thrd_success)
        return 2;
    int ra = 0, rb = 0;
    thrd_join(a, &ra);
    thrd_join(b, &rb);
    if (ra != 100 * 10 + 4950)
        return 3;
    if (rb != 100 * 20 + 4950)
        return 4;
    if (_frame_params_threads_add(20, 22) != 42)
        return 5;
    return 42;
}

#include <stdlib.h>

#include <string.h>

// [from test_thread_safety_double_lock]
// Thread safety: double-lock detection → DEADLOCK on stderr (exit 42).
[[cccc::test(return = 42, flags = "-fthread-safety",
                    expect_stderr = "DEADLOCK")]]
int test_thread_safety_double_lock(void) {
    static mtx_t ts_m;
    static int ts_dlock_worker(void *arg) {
        (void)arg;
        mtx_lock(&ts_m);
        mtx_lock(&ts_m);
        mtx_unlock(&ts_m);
        mtx_unlock(&ts_m);
        return 0;
    }
    thrd_t t;
    mtx_init(&ts_m, mtx_plain);
    if (thrd_create(&t, ts_dlock_worker, 0) != thrd_success)
        return 1;
    thrd_join(t, 0);
    mtx_destroy(&ts_m);
    return 42;
}

// [from test_thread_safety_lock_order]
// Thread safety: lock-order inversion → LOCK ORDER on stderr (exit 42).
[[cccc::test(return = 42, flags = "-fthread-safety",
                    expect_stderr = "LOCK ORDER")]]
int test_thread_safety_lock_order(void) {
    static mtx_t ts_l1, ts_l2;
    static int ts_thread_a(void *arg) {
        (void)arg;
        mtx_lock(&ts_l1);
        mtx_lock(&ts_l2);
        mtx_unlock(&ts_l2);
        mtx_unlock(&ts_l1);
        return 0;
    }
    static int ts_thread_b(void *arg) {
        (void)arg;
        mtx_lock(&ts_l2);
        mtx_lock(&ts_l1);
        mtx_unlock(&ts_l1);
        mtx_unlock(&ts_l2);
        return 0;
    }
    thrd_t ta, tb;
    mtx_init(&ts_l1, mtx_plain);
    mtx_init(&ts_l2, mtx_plain);
    if (thrd_create(&ta, ts_thread_a, 0) != thrd_success)
        return 1;
    thrd_join(ta, 0);
    if (thrd_create(&tb, ts_thread_b, 0) != thrd_success)
        return 2;
    thrd_join(tb, 0);
    mtx_destroy(&ts_l1);
    mtx_destroy(&ts_l2);
    return 42;
}

// [from test_thread_safety_race]
// Thread safety: unsynchronized shared-counter race → DATA RACE DETECTED (exit
// 42).
[[cccc::test(return = 42, flags = "-fthread-safety",
                    expect_stderr = "DATA RACE DETECTED")]]
int test_thread_safety_race(void) {
    static int *ts_shared;
    static int ts_inc(void *arg) {
        (void)arg;
        *ts_shared = *ts_shared + 1;
        return 0;
    }
    int x     = 0;
    ts_shared = &x;
    thrd_t a, b;
    if (thrd_create(&a, ts_inc, 0) != thrd_success)
        return 1;
    if (thrd_create(&b, ts_inc, 0) != thrd_success)
        return 2;
    thrd_join(a, 0);
    thrd_join(b, 0);
    return 42;
}

// [from test_thread_safety_atomic_mix_runtime]
// Thread safety: mixed atomic/non-atomic access → MIXED ATOMIC/NON-ATOMIC (exit
// 42).
#include <stdatomic.h>
[[cccc::test(return = 42, flags = "-fthread-safety",
                    expect_stderr = "MIXED ATOMIC/NON-ATOMIC ACCESS DETECTED")]]
int test_thread_safety_atomic_mix_runtime(void) {
    static _Atomic int ts_shared_at = 0;
    static int ts_plain_read(void *arg) {
        (void)arg;
        int *p = (int *)&ts_shared_at;
        int  v = *p;
        return v;
    }
    atomic_store(&ts_shared_at, 1);
    thrd_t t;
    if (thrd_create(&t, ts_plain_read, 0) != thrd_success)
        return 1;
    thrd_join(t, 0);
    return 42;
}

// [from test_stack_overflow_large_frame]
// Large stack frame (500 000 longs) should trigger stack overflow detection.
[[cccc::test(expect_runtime_error = true)]]
int test_stack_overflow_large_frame(void) {
    long long arr[500000];
    arr[0] = 42;
    return (int)arr[0];
}

// [from test_tagging_simple]
// Simple malloc/free round trip.
[[cccc::test(return = 42)]]
int test_tagging_simple(void) {
    int *ptr   = (int *)malloc(sizeof(int));
    *ptr       = 42;
    int result = *ptr;
    free(ptr);
    return result;
}

#pragma cccc suite end
