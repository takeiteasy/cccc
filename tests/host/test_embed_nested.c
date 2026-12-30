// cc_call from a host function that guest code called, through the public
// header alone.

#include <stdio.h>
#include <string.h>

#include "cccc.h"

static int             failures;
static VirtualMachine *vm;
static _Thread_local int       inner_rc;
static _Thread_local long long inner_ret;
static _Thread_local char      inner_fault[256];

#define CHECK(c)                                                 \
    do {                                                         \
        if (!(c)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                          \
        }                                                        \
    } while (0)

static void add(const char *source) {
    if (cc_compile_string(vm, "unit.c", source) != 0) {
        cc_print_all_errors(vm);
        failures++;
    }
}

static int call(const char *name, long long arg, long long *ret) {
    CcArgs a = {.ints = {arg}, .nints = 1};
    *ret     = -999;
    return cc_call(vm, name, &a, ret, NULL);
}

static long long value(const char *name, long long arg) {
    long long ret;
    return call(name, arg, &ret) == 0 ? ret : -999;
}

// The guest's way back in: calls the guest function `name`.
static long long back(const char *name, long long arg) {
    inner_rc = call(name, arg, &inner_ret);
    snprintf(inner_fault, sizeof inner_fault, "%s", cc_fault_message(vm));
    return inner_rc == 0 ? inner_ret : -1;
}

static long long back_run(void) {
    char *argv[] = {"x", NULL};
    return cc_run(vm, 1, argv);
}

static long long back_compile(long long bad) {
    if (cc_compile_string(vm, "late.c",
                          "[[gnu::constructor]] static void c(void) { made = 5; }\n"
                          "int late(int n) { return n + made; }\n"
                          "int swap(int n) { return n + 2000; }\n"))
        return -1;
    if (bad && cc_compile_string(vm, "bad.c", "int late(int n) { return x; }") !=
                   -1)
        return -2;
    return value("late", 10);
}

static double back_double(double x) {
    CcArgs a = {.flts = {x, 2.0}, .nflts = 2};
    double r = 0;
    return cc_call(vm, "scale", &a, NULL, &r) == 0 ? r : -1;
}

static const char program[] =
    "#include <stdlib.h>\n"
    "#include <setjmp.h>\n"
    "#include <threads.h>\n"
    "long long back(const char *, long long);\n"
    "long long back_run(void);\n"
    "long long back_compile(long long);\n"
    "double back_double(double);\n"
    "int made, atexits;\n"
    // Fills the stack an outer frame would lose.
    "int twice(int n) {\n"
    "    int v[200];\n"
    "    for (int i = 0; i < 200; i++) v[i] = n;\n"
    "    return v[7] * 2;\n"
    "}\n"
    "int guarded(const char *f, int n, int *r) {\n"
    "    int k[32]; double d = n + 0.5;\n"
    "    for (int i = 0; i < 32; i++) k[i] = i + n;\n"
    "    char vla[n + 8]; for (int i = 0; i < n + 8; i++) vla[i] = (char)i;\n"
    "    *r = (int)back(f, n);\n"
    "    for (int i = 0; i < 32; i++) if (k[i] != i + n) return 0;\n"
    "    for (int i = 0; i < n + 8; i++) if (vla[i] != (char)i) return 0;\n"
    "    return d == n + 0.5;\n"
    "}\n"
    "int outer(int n) { int r; return guarded(\"twice\", n, &r) ? r + n : -5; }\n"
    "int deep(int n) {\n"
    "    int r;\n"
    "    if (n == 0) return 1;\n"
    "    if (!guarded(\"deep\", n - 1, &r)) return -5;\n"
    "    return r + n;\n"
    "}\n"
    "void note(void) { atexits++; }\n"
    "int divide(int n) { char big[n + 64]; big[0] = 0; return 1 / big[0]; }\n"
    "int leave(int n) { atexit(note); exit(n); }\n"
    "int stop(int n) { abort(); }\n"
    "int recurse(int n) { int v[4000]; v[0] = n; return recurse(n + 1) + v[0]; }\n"
    "jmp_buf env;\n"
    "int jump(int n) { longjmp(env, 1); }\n"
    "int fails(int which) {\n"
    "    static const char *const f[] = {\"divide\", \"leave\", \"stop\", \"recurse\",\n"
    "                                    \"jump\", \"nothing\"};\n"
    "    int r;\n"
    "    if (setjmp(env)) return -7;\n"
    "    if (!guarded(f[which], 3, &r)) return -5;\n"
    "    if (twice(4) != 8) return -6;\n"
    "    return r + 100;\n"
    "}\n"
    "int runs(int n) { return (int)back_run() + n; }\n"
    "int compiles(int bad) {\n"
    "    int k[8]; for (int i = 0; i < 8; i++) k[i] = i;\n"
    "    int r = (int)back_compile(bad);\n"
    "    for (int i = 0; i < 8; i++) if (k[i] != i) return -5;\n"
    "    return r;\n"
    "}\n"
    "int swap(int n) { return n; }\n"
    "int swapped(int n) { int was = swap(n); compiles(0); return was + swap(n); }\n"
    "double scale(double a, double b) { return a * b; }\n"
    "double doubles(double x) { double y = x + 1; return back_double(x) + y; }\n"
    "int compare(const void *a, const void *b) {\n"
    "    return (int)back(\"twice\", *(int *)a) - (int)back(\"twice\", *(int *)b);\n"
    "}\n"
    "int sorts(int n) {\n"
    "    int v[] = {5, 3, 9, 1};\n"
    "    qsort(v, 4, sizeof *v, compare);\n"
    "    return v[0] * 1000 + v[1] * 100 + v[2] * 10 + v[3];\n"
    "}\n"
    "int worker(void *arg) {\n"
    "    int bad = 0, r;\n"
    "    for (int i = 0; i < 50; i++) {\n"
    "        bad |= !guarded(\"twice\", i % 5, &r);\n"
    "        thrd_yield();\n"
    "    }\n"
    "    return bad;\n"
    "}\n"
    "int threads(int n) {\n"
    "    thrd_t t[4]; int bad = 0, r;\n"
    "    for (int i = 0; i < 4; i++) thrd_create(&t[i], worker, 0);\n"
    "    for (int i = 0; i < 50; i++) { bad |= !guarded(\"twice\", 3, &r); bad |= r != 6; thrd_yield(); }\n"
    "    for (int i = 0; i < 4; i++) { thrd_join(t[i], &r); bad |= r; }\n"
    "    return bad;\n"
    "}\n"
    "int main(int argc, char **argv) {\n"
    "    int r;\n"
    "    if (!guarded(\"leave\", 9, &r) || atexits) return 1;\n"
    "    return outer(10);\n"
    "}\n";

static void ways_to_fail(void) {
    static const struct {
        int         rc;
        long long   ret;
        const char *fault;
    } want[] = {{-1, -999, "ZERO"}, {CC_CALL_EXITED, 3, NULL},
                {CC_CALL_EXITED, 134, NULL}, {-1, -999, "OVERFLOW"},
                {-1, -999, NULL}, {-1, -999, NULL}};
    for (int round = 0; round < 3; round++)
        for (int i = 0; i < 6; i++) {
            long long ret;
            int       rc = call("fails", i, &ret);
            if (rc != 0 || ret != 99 || inner_rc != want[i].rc ||
                inner_ret != want[i].ret ||
                (want[i].fault && !strstr(inner_fault, want[i].fault))) {
                fprintf(stderr, "FAIL way %d: outer %d %lld, inner %d %lld '%s'\n",
                        i, rc, ret, inner_rc, inner_ret, inner_fault);
                failures++;
            }
        }
}

// Threads that end, or overlap, while one of them is in a nested call.
static const char thread_program[] =
    "#include <stdlib.h>\n"
    "#include <stdio.h>\n"
    "#include <threads.h>\n"
    "#include <pthread.h>\n"
    "long long back(const char *, long long);\n"
    "void saw(int);\n"
    "_Atomic int step;\n"
    "void until(int n) { while (step < n) thrd_yield(); }\n"
    "void note(void) { saw(1); }\n"
    "int spin(int n) { step = 1; until(99); return n; }\n"
    "int inner_a(int n) { step = 1; until(2); return n; }\n"
    "int inner_b(int n) { step = 2; until(3); return n; }\n"
    "int leave(int n) { exit(n); }\n"
    "int quit(int n) { pthread_exit((void *)7L); }\n"
    "int crash(int n) { return 1 / (n - n); }\n"
    "int in_spin(void *a) { back(\"spin\", 1); return 0; }\n"
    "int in_a(void *a) { back(\"inner_a\", 1); step = 3; return 0; }\n"
    "int in_b(void *a) { until(1); back(\"inner_b\", 1); step = 4; return 0; }\n"
    "int in_leave(void *a) { return (int)back(\"leave\", 3) + 50; }\n"
    "int in_crash(void *a) { return (int)back(\"crash\", 3) + 50; }\n"
    "void *in_quit(void *a) { back(\"quit\", 1); return (void *)8L; }\n"
    "int exiter(void *a) { until(1); exit(6); }\n"
    "int main(int argc, char **argv) {\n"
    "    thrd_t a, b; pthread_t p; void *v; int r;\n"
    "    step = 0; atexit(note);\n"
    "    switch (argc) {\n"
    "    case 1: thrd_create(&a, in_spin, 0); until(1); exit(5);\n"
    "    case 2: thrd_create(&a, in_a, 0); thrd_create(&b, in_b, 0);\n"
    "            until(4); exit(5);\n"
    "    case 3: thrd_create(&a, exiter, 0); back(\"spin\", 1); return 1;\n"
    "    case 4: thrd_create(&a, in_leave, 0); thrd_join(a, &r); return r;\n"
    "    case 5: thrd_create(&a, in_crash, 0); thrd_join(a, &r); return r;\n"
    "    case 6: pthread_create(&p, 0, in_quit, 0); pthread_join(p, &v);\n"
    "            return (int)(long)v;\n"
    "    }\n"
    "    return 0;\n"
    "}\n";

static int  handlers;
static void saw(int n) {
    handlers += n;
}

static void threads_end(uint32_t flags) {
    static const int want[] = {5, 5, 6, 49, 49, 7};
    for (int i = 0; i < 6; i++) {
        vm = cc_new(flags);
        cc_register_cfunc(vm, "back", (void *)back, 2, 0);
        cc_register_cfunc(vm, "saw", (void *)saw, 1, 0);
        add(thread_program);
        char *argv[] = {"x", "x", "x", "x", "x", "x", NULL};
        handlers     = 0;
        int rc       = cc_run(vm, i + 1, argv);
        if (rc != want[i] || handlers != 1) {
            fprintf(stderr, "FAIL threads %d: %d, want %d; %d handlers\n",
                    i + 1, rc, want[i], handlers);
            failures++;
        }
        cc_free(vm);
    }
}

static void all(uint32_t flags) {
    vm = cc_new(flags);
    cc_register_cfunc(vm, "back", (void *)back, 2, 0);
    cc_register_cfunc(vm, "back_run", (void *)back_run, 0, 0);
    cc_register_cfunc(vm, "back_compile", (void *)back_compile, 1, 0);
    cc_register_cfunc(vm, "back_double", (void *)back_double, 1, 1);
    add(program);

    CHECK(value("outer", 10) == 30);
    CHECK(value("deep", 20) == 211);
    ways_to_fail();
    CHECK(value("runs", 1) == 0);
    CHECK(strstr(cc_fault_message(vm), "use cc_call"));
    CcArgs a = {.flts = {4.0}, .nflts = 1};
    double d = 0;
    CHECK(cc_call(vm, "doubles", &a, NULL, &d) == 0 && d == 13.0);
    CHECK(value("compiles", 1) == 15);
    CHECK(value("swapped", 1) == 2001 + 2001);
    CHECK(value("sorts", 0) == 1359);
    CHECK(value("threads", 0) == 0);
    CHECK(value("compiles", 1) == 15);
    ways_to_fail();
    CHECK(cc_run(vm, 0, NULL) == 30);
    CHECK(value("outer", 10) == 30);
    cc_free(vm);
}

int main(void) {
    threads_end(0);
    threads_end(CCCC_UAF_DETECTION);
    all(0);
    all(CCCC_BOUNDS_CHECKS | CCCC_UAF_DETECTION | CCCC_TYPE_CHECKS);
    if (failures)
        return 1;
    printf("PASS: calls from host functions\n");
    return 0;
}
