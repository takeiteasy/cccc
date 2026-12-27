// Calls compiled functions by name through the public header alone.

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "cccc.h"

static int failures;

#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);  \
            failures++;                                           \
        }                                                         \
    } while (0)

// Threads a call started keep running between and during later calls. Two of
// them end behind the last call, before the VM is freed.
static void calls_beside_threads(void) {
    VirtualMachine *vm = cc_new(0);
    if (cc_compile_string(
            vm, "threads.c",
            "#include <threads.h>\n"
            "static int stop, live;\n"
            "static _Thread_local int mine = 5;\n"
            "static int worker(void *arg) {\n"
            "    volatile int local[64];\n"
            "    for (int i = 0; i < 64; i++) local[i] = 77;\n"
            "    mine = 6;\n"
            "    while (!stop) {\n"
            "        thrd_yield();\n"
            "        for (int i = 0; i < 64; i++)\n"
            "            if (local[i] != 77) stop = 2;\n"
            "        if (mine != 6) stop = 3;\n"
            "    }\n"
            "    struct timespec ms = {0, 5000000};\n"
            "    thrd_sleep(&ms, 0);\n"
            "    live--;\n"
            "    return 0;\n"
            "}\n"
            "int start(void) {\n"
            "    for (int i = 0; i < 4; i++) {\n"
            "        thrd_t t;\n"
            "        if (thrd_create(&t, worker, 0) != thrd_success) return 0;\n"
            "        live++;\n"
            "        if (i % 2) thrd_detach(t);\n"
            "    }\n"
            "    return 1;\n"
            "}\n"
            "int depth(int n) { return n ? 1 + depth(n - 1) : mine; }\n"
            "double half(int n) { return n / 2.0; }\n"
            "static volatile int zero;\n"
            "int fault(void) { return 1 / zero; }\n"
            "int finish(void) { int was = stop; stop = 1; return was; }\n"
            "int main(void) { return 0; }\n") != 0) {
        cc_print_all_errors(vm);
        failures++;
        return;
    }
    long long ret  = 0;
    double    fret = 0;
    CHECK(cc_call(vm, "start", NULL, &ret, NULL) == 0);
    int wrong = 0;
    for (int i = 0; i < 2000; i++) {
        CcArgs a = {.ints = {37}, .nints = 1};
        if (cc_call(vm, "depth", &a, &ret, NULL) != 0 || ret != 42)
            wrong++;
        if (cc_call(vm, "half", &a, NULL, &fret) != 0 || fret != 18.5)
            wrong++;
        if (i % 1000 == 0 && cc_call(vm, "fault", NULL, &ret, NULL) != -1)
            wrong++;
    }
    CHECK(wrong == 0);
    CHECK(cc_call(vm, "finish", NULL, &ret, NULL) == 0 && ret == 0);
    usleep(100000);
    cc_free(vm);
}

// A runtime error outside main's own calls is cc_run's result; the host goes on.
static void faults_reach_the_host(void) {
    static const char *const where[] = {"CALLBACK", "THREAD", "HANDLER",
                                        "CONSTRUCTOR"};
    for (int i = 0; i < 4; i++) {
        VirtualMachine *vm = cc_new(0);
        char            src[1200];
        snprintf(src, sizeof src,
                 "#define %s 1\n"
                 "#include <stdlib.h>\n"
                 "#include <threads.h>\n"
                 "static int order(const void *a, const void *b) {\n"
                 "    __builtin_trap();\n"
                 "}\n"
                 "static int work(void *arg) { __builtin_trap(); }\n"
                 "static void bye(void) { __builtin_trap(); }\n"
                 "#ifdef CONSTRUCTOR\n"
                 "[[gnu::constructor]] static void init(void) { bye(); }\n"
                 "#endif\n"
                 "int fine(void) { return 5; }\n"
                 "int main(void) {\n"
                 "#ifdef CALLBACK\n"
                 "    int v[2] = {2, 1};\n"
                 "    qsort(v, 2, sizeof *v, order);\n"
                 "#elifdef THREAD\n"
                 "    thrd_t t;\n"
                 "    thrd_create(&t, work, 0);\n"
                 "    thrd_join(t, 0);\n"
                 "#elifdef HANDLER\n"
                 "    atexit(bye);\n"
                 "#endif\n"
                 "    return 3;\n"
                 "}\n",
                 where[i]);
        CHECK(cc_compile_string(vm, "fault.c", src) == 0);
        char *argv[] = {"fault", NULL};
        CHECK(cc_run(vm, 1, argv) == -1);
        long long ret = 0;
        CHECK(cc_call(vm, "fine", NULL, &ret, NULL) == 0 && ret == 5);
        cc_free(vm);
    }
}

// With the debugger on, a call runs the function named, not main.
static void calls_with_the_debugger(void) {
    VirtualMachine *vm = cc_new(CCCC_ENABLE_DEBUGGER);
    CHECK(cc_compile_string(vm, "debug.c",
                            "static int runs;\n"
                            "int seven(void) { return 7; }\n"
                            "int count(void) { return runs; }\n"
                            "int main(void) { return ++runs; }\n") == 0);
    long long ret = 0;
    CHECK(cc_call(vm, "seven", NULL, &ret, NULL) == 0 && ret == 7);
    CHECK(cc_call(vm, "count", NULL, &ret, NULL) == 0 && ret == 0);
    cc_free(vm);
}

// Thread-locals last from call to call, as globals do; a new run resets them.
static void thread_locals_last(void) {
    VirtualMachine *vm = cc_new(0);
    CHECK(cc_compile_string(vm, "locals.c",
                            "static _Thread_local int n = 1;\n"
                            "[[gnu::constructor]] static void up(void) { n += 4; }\n"
                            "int next(void) { return n++; }\n"
                            "int main(void) { return next(); }\n") == 0);
    long long ret = 0;
    CHECK(cc_call(vm, "next", NULL, &ret, NULL) == 0 && ret == 5);
    CHECK(cc_call(vm, "next", NULL, &ret, NULL) == 0 && ret == 6);
    CHECK(cc_run(vm, 0, NULL) == 5);
    CHECK(cc_run(vm, 0, NULL) == 5);
    CHECK(cc_call(vm, "next", NULL, &ret, NULL) == 0 && ret == 6);
    cc_free(vm);
}

int main(void) {
    thread_locals_last();
    calls_with_the_debugger();
    faults_reach_the_host();
    calls_beside_threads();
    VirtualMachine *vm = cc_new(0);
    CHECK(vm);
    int rc = cc_compile_string(
        vm, "call.c",
        "int counter = 5;\n"
        "[[gnu::constructor]] void init(void) { counter = 100; }\n"
        "int add(int a, int b) { return a + b + counter; }\n"
        "double scale(double x, int k) { return x * k; }\n"
        "int doubled(float x) { return (int)(x * 2); }\n"
        "long ten(long a, long b, long c, long d, long e, long f, long g,\n"
        "         long h, long i, long j) {\n"
        "    return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h + 9*i + 10*j;\n"
        "}\n"
        "int main(void) { return 0; }\n");
    if (rc != 0) {
        cc_print_all_errors(vm);
        return 1;
    }

    long long ret  = 0;
    double    fret = 0;
    CcArgs    a    = {.ints = {40, 2}, .nints = 2};
    CHECK(cc_call(vm, "add", &a, &ret, &fret) == 0 && ret == 142);

    CcArgs b = {.ints = {3}, .nints = 1, .flts = {1.5}, .nflts = 1};
    CHECK(cc_call(vm, "scale", &b, &ret, &fret) == 0 && fret == 4.5);

    CcArgs c = {.flts = {5.0}, .f32 = {true}, .nflts = 1};
    CHECK(cc_call(vm, "doubled", &c, &ret, &fret) == 0 && ret == 10);

    long long stack[2] = {9, 10};
    CcArgs    d        = {.ints  = {1, 2, 3, 4, 5, 6, 7, 8},
                          .nints = 8,
                          .stack = stack,
                          .nstack = 2};
    CHECK(cc_call(vm, "ten", &d, &ret, NULL) == 0 && ret == 385);

    CHECK(cc_call(vm, "no_such_function", NULL, &ret, NULL) == -1);
    CHECK(cc_call(vm, "add", &a, &ret, NULL) == 0 && ret == 142);
    cc_free(vm);

    if (failures)
        return 1;
    printf("PASS: cc_call\n");
    return 0;
}
