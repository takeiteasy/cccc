/*
 CCCC: Comprehensiev C Compensation Compiler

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

// Host-side test for guest threads that outlive the REPL unit creating them.
// Each case runs in a child, so a crash is a failure of that case.

#include "bytecode.h"
#include "vm_runtime.h"
#include "tooling.h"
#include "tooling.h"

#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

static int failed = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

static VirtualMachine vm;

static long long eval(const char *expr) {
    long long v  = -999999;
    int       rc = cc_repl_eval(&vm, expr, &v);
    CHECK(rc == 0, "eval failed: %s", expr);
    return v;
}

static void run(const char *src) {
    CHECK(cc_repl_eval(&vm, src, NULL) == 0, "unit failed: %s", src);
}

// The host stands in for the prompt waiting for input.
static void wait_at_prompt(void) {
    usleep(50 * 1000);
}

static void test_join(void) {
    run("int twice(void *p) { return 2 * *(int *)p; }");
    run("int arg = 21; int res;");
    eval("thrd_create(&th, twice, &arg)");
    wait_at_prompt();
    CHECK(eval("thrd_join(th, &res)") == 0, "join");
    CHECK(eval("res") == 42, "the worker's result");
}

static void test_detach(void) {
    run("volatile int done;");
    run("int finish(void *p) { done = 1; return 0; }");
    eval("thrd_create(&th, finish, 0)");
    eval("thrd_detach(th)");
    wait_at_prompt();
    CHECK(eval("done") == 1, "a thread runs while the prompt waits");
    run("int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }");
    CHECK(eval("fib(15)") == 610, "an evaluation after the thread ended");
}

static void test_compile_beside_thread(void) {
    run("volatile int go; volatile int spins;");
    run("int spin(void *p) { while (!go) { spins++; thrd_yield(); }"
        " return 7; }");
    eval("thrd_create(&th, spin, 0)");
    wait_at_prompt();
    CHECK(eval("spins > 0") == 1, "the thread is running");
    run("int square(int x) { return x * x; }");
    CHECK(eval("square(9)") == 81, "a function defined beside a thread");
    CHECK(cc_repl_eval(&vm, "nope + 1", NULL) != 0, "bad line refused");
    run("int res;");
    eval("go = 1");
    eval("thrd_join(th, &res)");
    CHECK(eval("res") == 7, "the thread finishes");
}

static void test_blocking_evaluation(void) {
    run("struct timespec { long tv_sec; long tv_nsec; };");
    run("int thrd_sleep(const struct timespec *d, struct timespec *r);");
    run("int nap(void *p) { struct timespec d = {0, 20000000};"
        " thrd_sleep(&d, 0); return 5; }");
    run("int both(void) { int res = 0; thrd_create(&th, nap, 0);"
        " thrd_join(th, &res); return res; }");
    CHECK(eval("both()") == 5, "join inside an evaluation");
    CHECK(eval("both()") == 5, "and again");
}

// Runs cc_run_repl over `session` on a VM of its own. It exits 0 itself when a
// thread is still running at end of input; 3 here means it returned.
static void end_session(const char *session, const char *name) {
    pid_t child = fork();
    if (child == 0) {
        alarm(30);
        FILE *in = tmpfile();
        fputs(session, in);
        rewind(in);
        dup2(fileno(in), STDIN_FILENO);
        static VirtualMachine session_vm;
        cc_init(&session_vm, 0);
        init_mode_macros(&session_vm, NULL);
        register_threads_functions(&session_vm);
        cc_run_repl(&session_vm, NULL, 0);
        _exit(3);
    }
    int status = -1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0,
          "%s (status %d)", name, status);
}

#define DECLS                                                                  \
    "typedef void *thrd_t;\n"                                                  \
    "int thrd_create(thrd_t *t, int (*f)(void *), void *a);\n"                 \
    "void thrd_yield(void);\n"                                                 \
    "thrd_t th; volatile int go;\n"

static void in_child(void (*test)(void), const char *name) {
    pid_t child = fork();
    if (child == 0) {
        alarm(30);
        run("typedef void *thrd_t;");
        run("int thrd_create(thrd_t *t, int (*f)(void *), void *a);");
        run("int thrd_join(thrd_t t, int *res);");
        run("int thrd_detach(thrd_t t);");
        run("void thrd_yield(void);");
        run("thrd_t th;");
        test();
        _exit(failed);
    }
    int status = -1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0,
          "%s (status %d)", name, status);
}

int main(void) {
    cc_init(&vm, 0);
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    register_threads_functions(&vm);
    cc_repl_init(&vm);

    in_child(test_join, "join on a later line");
    in_child(test_detach, "detach");
    in_child(test_compile_beside_thread, "compile beside a thread");
    in_child(test_blocking_evaluation, "blocking evaluation");
    end_session(DECLS "int spin(void *p) { while (!go) thrd_yield(); return 0; }\n"
                      "thrd_create(&th, spin, 0)\n"
                      ":type go\n",
                "end with a waiting thread");
    // It stops yielding only once created, or thrd_create might not return.
    end_session(DECLS "int busy(void *p) { while (!go) thrd_yield();"
                      " for (;;) go++; return 0; }\n"
                      "thrd_create(&th, busy, 0)\n"
                      "go = 1\n",
                "end with a thread that never yields");

    cc_destroy(&vm);
    if (!failed)
        printf("PASS: repl threads\n");
    return failed;
}
