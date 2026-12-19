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

// Host-side test for globals declared in one REPL unit and defined in a later
// one, and for what a refused unit leaves behind.

#include "bytecode.h"
#include "vm_runtime.h"
#include "debug.h"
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

static void refused(const char *src) {
    CHECK(cc_repl_eval(&vm, src, NULL) != 0, "unit accepted: %s", src);
}

static void test_later_definition(void) {
    run("extern int x;");
    run("int x = 5;");
    CHECK(eval("x") == 5, "extern then definition");

    run("int y;");
    run("int y = 7;");
    CHECK(eval("y") == 7, "tentative then definition");

    run("extern int *p;");
    run("int v = 3;");
    run("int *p = &v;");
    CHECK(eval("*p") == 3, "pointer initializer");

    run("extern int arr[2];");
    run("int get(void) { return arr[1]; }");
    run("int arr[2] = {8, 9};");
    CHECK(eval("get()") == 9, "code compiled earlier sees the initializer");
}

static void test_values_stay(void) {
    run("int g = 1;");
    eval("g = 99");
    run("int unrelated;");
    CHECK(eval("g") == 99, "an initializer is placed once");

    run("extern int h;");
    run("int h = 1;");
    eval("h = 50");
    run("extern int h;");
    CHECK(eval("h") == 50, "a redeclaration keeps the value");
}

static void test_refused_definition(void) {
    run("extern int w;");
    refused("int w = 5, z = nope;");
    CHECK(eval("w") == 0, "a refused unit writes nothing");
    run("int w = 6;");
    CHECK(eval("w") == 6, "definition after a refusal");

    run("extern int *wp;");
    refused("int *wp = &v, *wq = nope;");
    run("int *wp = &y;");
    CHECK(eval("*wp") == 7, "relocation after a refusal");

    refused("int q = nope;");
    run("int q = 1;");
    CHECK(eval("q") == 1, "a refused variable is forgotten");
    CHECK(eval("g") == 99, "its neighbours are untouched");

    refused("int fq(void) { return nope; }");
    run("int fq = 2;");
    CHECK(eval("fq") == 2, "a refused function's name is free");
}

static void test_refused_relocation(void) {
    run("extern int nv;");
    run("extern int *np;");
    refused("int *np = &nv;");
    CHECK(eval("np == 0") == 1, "the pointer's bytes are put back");
    run("int *np = &y;");
    CHECK(eval("*np") == 7, "definition after a refused relocation");
}

static void test_incomplete_array(void) {
    run("extern int a[];");
    run("int b = 9;");
    run("int *early;");
    run("early = a;");
    run("int third(void) { return a[2]; }");
    run("int a[3] = {1, 2, 3};");
    CHECK(eval("third()") == 3, "code compiled earlier sees the array");
    CHECK(eval("early == a") == 1, "the address does not move");
    eval("early[1] = 20");
    CHECK(eval("a[1]") == 20, "a pointer taken earlier reaches it");
    CHECK(eval("b") == 9, "the neighbour is untouched");
    CHECK(cc_is_valid_vm_address(&vm, (void *)eval("(long)a")),
          "the printer and debugger can read it");

    run("struct late;");
    run("struct late s;");
    run("int next = 9;");
    run("struct late { int v; };");
    eval("s.v = 5");
    CHECK(eval("s.v") == 5, "a completed struct has storage");
    CHECK(eval("next") == 9, "its neighbour is untouched");
}

static void test_headroom_limit(void) {
    run("extern int huge[];");
    refused("int huge[1 << 20];");
    run("int huge[4];");
    CHECK(eval("sizeof(huge)") == 4 * sizeof(int), "a fitting size is taken");

    run("struct big;");
    run("struct big wide;");
    run("struct big { char c[2 << 20]; };");
    refused("wide.c[0]");
    refused("char *wp2 = &wide.c[0];");
    run("int still = 4;");
    CHECK(eval("still") == 4, "the session continues");

    int slots = vm.unsized_slots;
    refused("extern int dropped[]; int bad = nope;");
    CHECK(vm.unsized_slots == slots, "a refused unit gives back its slot");
}

static void test_thread_local(void) {
    run("_Thread_local int t = 4;");
    CHECK(eval("t") == 4, "initializer");
    run("int *tp;");
    run("tp = &t;");
    eval("t = 11");
    run("_Thread_local int u = 5;");
    CHECK(eval("u") == 5, "a later thread-local");
    CHECK(eval("t") == 11, "an earlier value is kept");
    CHECK(eval("*tp == 11 && tp == &t") == 1, "its address does not move");

    run("extern _Thread_local int later;");
    run("_Thread_local int later = 8;");
    CHECK(eval("later") == 8, "a later definition initializes");

    refused("_Thread_local int r = 1, r2 = nope;");
    run("_Thread_local int r = 2;");
    CHECK(eval("r") == 2, "a refused thread-local is forgotten");
}

static void test_conflicting_redecl(void) {
    run("int same = 1;");
    refused("char same;");
    refused("struct big; struct big same;");
    CHECK(eval("same") == 1, "a refused redeclaration keeps the value");
    run("extern int same;");
    run("int same;");

    refused("double clash; int clash;");
    run("double clash;");
}

static void test_mixed_units(void) {
    run("struct mix mv;");
    CHECK(eval("struct mix { int a; }; mv.a = 42; mv.a") == 42,
          "a type completed and used on one line");
    CHECK(eval("int one; one = 1;; one + 1") == 2, "declaration then expressions");
    CHECK(eval("one = 5; one") == 5, "several expressions");
    CHECK(eval("int two = 2; two = 3; int three = 4; two + three") == 7,
          "declarations between expressions");
    run("struct pt { int x; }; struct pt mkpt(void) {"
        " return (struct pt){9}; }");
    CHECK(eval("mkpt(); int after(void) { return 1; } mkpt().x + after()") ==
              10,
          "temporaries survive a later definition");

    refused("int gone; gone = 1; gone +");
    refused("gone");
    refused("int gone; nosuch");
    refused("gone");
}

static int define_mid(void) {
    _exit(cc_redefine_function(&vm, "_Thread_local int mid = 6;") ? 0 : 1);
}

// In a child, which exits while the new thread is still running.
static void test_thread_local_with_threads(void) {
    pid_t child = fork();
    if (child == 0) {
        cc_register_cfunc(&vm, "define_mid", (void *)define_mid, 0, 0);
        run("int define_mid(void);");
        run("typedef void *thrd_t;");
        run("int thrd_create(thrd_t *t, int (*f)(void *), void *a);");
        run("void thrd_yield(void);");
        run("volatile int go;");
        run("int spin(void *p) { while (!go) thrd_yield(); return 0; }");
        run("thrd_t th;");
        run("int spawn(void) { thrd_create(&th, spin, 0);"
            " return define_mid(); }");
        eval("spawn()");
        _exit(1);
    }
    int status = -1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0,
          "a thread-local is refused while a thread is live");
}

int main(void) {
    cc_init(&vm, 0);
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    register_threads_functions(&vm);
    cc_repl_init(&vm);

    test_later_definition();
    test_values_stay();
    test_refused_definition();
    test_refused_relocation();
    test_incomplete_array();
    test_headroom_limit();
    test_thread_local();
    test_conflicting_redecl();
    test_mixed_units();
    test_thread_local_with_threads();

    cc_destroy(&vm);
    if (!failed)
        printf("PASS: repl globals\n");
    return failed;
}
