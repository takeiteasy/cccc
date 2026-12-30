// Code without main, and more than one compile into one VM, through the public
// header alone.

#include <stdio.h>
#include <stdlib.h>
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

// Compiles from memory that is gone afterwards.
static int compile(VirtualMachine *vm, const char *source) {
    char *name = strdup("unit.c"), *text = strdup(source);
    int   rc = cc_compile_string(vm, name, text);
    memset(name, 'x', strlen(name));
    memset(text, 'x', strlen(text));
    free(name);
    free(text);
    return rc;
}

static void add(VirtualMachine *vm, const char *source) {
    if (compile(vm, source) != 0) {
        fprintf(stderr, "FAIL: did not compile: %s\n", source);
        cc_print_all_errors(vm);
        failures++;
    }
}

static void refuse(VirtualMachine *vm, const char *source, const char *text) {
    CcDiagnostic d = {0};
    int          rc = compile(vm, source);
    if (rc != -1 || !cc_get_diagnostic(vm, 0, &d) ||
        !strstr(d.message, text) || (d.file && strcmp(d.file, "unit.c"))) {
        fprintf(stderr, "FAIL: %s\n gave %d '%s'\n", source, rc,
                d.message ? d.message : "");
        failures++;
    }
}

static long long call(VirtualMachine *vm, const char *name, long long arg) {
    CcArgs    a   = {.ints = {arg}, .nints = 1};
    long long ret = -999;
    return cc_call(vm, name, &a, &ret, NULL) == 0 ? ret : -999;
}

static void no_main(void) {
    VirtualMachine *vm = cc_new(0);
    add(vm, "static int n = 40;\nint more(int k) { return n += k; }\n");
    CHECK(call(vm, "more", 2) == 42);
    CHECK(cc_run(vm, 0, NULL) == -1);
    CHECK(strstr(cc_fault_message(vm), "main"));
    CHECK(call(vm, "more", 1) == 43);
    add(vm, "int more(int);\nint main(void) { return more(7); }\n");
    CHECK(cc_run(vm, 0, NULL) == 50);
    cc_free(vm);
}

static void units_share_a_scope(int empty_first) {
    VirtualMachine *vm = cc_new(0);
    if (empty_first)
        add(vm, "");
    add(vm, "#include <stdio.h>\n"
            "#include <string.h>\n"
            "#define TWICE(x) ((x) * 2)\n"
            "typedef struct { int x, y; } Point;\n"
            "enum { STEP = 5 };\n"
            "int total = 1;\n"
            "static int hidden(int n) { return n + STEP; }\n"
            "static inline int unused_yet(int n) { return n * 10; }\n"
            "int later(int);\n"
            "Point make(int x) { return (Point){x, x + 1}; }\n");
    add(vm, "#include <stdio.h>\n"
            "#include <stdlib.h>\n"
            "int sum(int x) {\n"
            "    Point p = make(TWICE(x));\n"
            "    char b[32];\n"
            "    snprintf(b, sizeof b, \"%d\", p.x + p.y);\n"
            "    total += (int)strlen(b);\n"
            "    return atoi(b) + hidden(0) + unused_yet(1);\n"
            "}\n");
    CHECK(call(vm, "sum", 10) == 41 + 5 + 10);
    add(vm, "int get(int unused) { return total; }\n");
    CHECK(call(vm, "get", 0) == 3);
    CHECK(cc_call(vm, "later", NULL, NULL, NULL) == -1);
    add(vm, "int later(int n) { return n - 1; }\n");
    CHECK(call(vm, "later", 3) == 2);
    add(vm, "");
    add(vm, "int (*table[])(int) = {later, sum};\n"
            "int pick(int i) { return table[i](10); }\n");
    CHECK(call(vm, "pick", 0) == 9);
    cc_free(vm);
}

static void redefinition(void) {
    VirtualMachine *vm = cc_new(0);
    add(vm, "int calls = 0;\n"
            "int f(int n) { calls++; return n + 1; }\n"
            "int g(int n) { return f(n) * 10; }\n"
            "int (*held)(int) = f;\n"
            "int through(int n) { return held(n); }\n");
    CHECK(call(vm, "g", 1) == 20);
    for (int i = 2; i < 6; i++) {
        char src[80];
        snprintf(src, sizeof src, "int f(int n) { calls++; return n + %d; }", i);
        add(vm, src);
        CHECK(call(vm, "f", 1) == 1 + i);
        CHECK(call(vm, "g", 1) == 10 * (1 + i));
        CHECK(call(vm, "through", 1) == 1 + i);
    }
    add(vm, "int count(int unused) { return calls; }\n");
    CHECK(call(vm, "count", 0) == 13);
    refuse(vm, "long f(long n) { return n; }\n", "different signature");
    refuse(vm, "int d(int n) { return 1; }\nint d(int n) { return 2; }\n",
           "redefinition of 'd'");
    refuse(vm, "int f(int n) { return 1; }\nint f(int n) { return 2; }\n",
           "redefinition of 'f'");
    CHECK(call(vm, "g", 1) == 60);
    cc_free(vm);
}

static void a_refused_unit_leaves_nothing(void) {
    VirtualMachine *vm = cc_new(0);
    add(vm, "#define K 3\n"
            "int state = 7;\n"
            "int later(int);\n"
            "int f(int n) { return n + state; }\n");
    CHECK(call(vm, "f", 1) == 8);
    for (int i = 0; i < 3; i++) {
        refuse(vm, "int f(int n) { return 0; }\nint broken(void) { return 1 +; }\n",
               "expected");
        refuse(vm, "#undef K\n#define K 4\nint extra = 1;\n"
                   "int later(int n) { return n; }\n"
                   "int f(int n) { return nowhere(n); }\n", "nowhere");
        refuse(vm, "int nowhere(int);\nint extra = 1;\n"
                   "int later(int n) { return n; }\n"
                   "int f(int n) { return nowhere(n); }\n", "nowhere");
        refuse(vm, "int h(void) {\n#include \"not_there.h\"\n}\n", "not_there.h");
        refuse(vm, "#if 1\nint h(void) { return 1; }\n", "");
        refuse(vm, "1 + 2;\n", "not an expression");
        refuse(vm, "int h(void) { return 1; }\nh();\n", "not an expression");
        refuse(vm, "[[gnu::constructor]] void c(void) { state = 0; }\n"
                   "int h(void) { return nope; }\n", "nope");
        CHECK(call(vm, "f", 1) == 8);
        CHECK(cc_call(vm, "later", NULL, NULL, NULL) == -1);
        CHECK(cc_call(vm, "h", NULL, NULL, NULL) == -1);
    }
    add(vm, "long extra = K;\nint k(int n) { return (int)extra + n; }\n"
            "int later(int n) { return n * 2; }\n");
    CHECK(!cc_has_errors(vm));
    CHECK(call(vm, "k", 1) == 4);
    CHECK(call(vm, "later", 4) == 8);
    cc_free(vm);
}

static void late_constructors(void) {
    VirtualMachine *vm = cc_new(0);
    add(vm, "int log_ = 0;\n"
            "[[gnu::constructor]] static void a(void) { log_ = log_ * 10 + 1; }\n"
            "int seen(int unused) { return log_; }\n");
    CHECK(call(vm, "seen", 0) == 1);
    add(vm, "[[gnu::constructor]] static void b(void) { log_ = log_ * 10 + 2; }\n"
            "[[gnu::constructor]] static void c(void) { log_ = log_ * 10 + 3; }\n");
    CHECK(call(vm, "seen", 0) == 123);
    CHECK(call(vm, "seen", 0) == 123);
    add(vm, "[[gnu::constructor]] static void b(void) { log_ = log_ * 10 + 4; }\n"
            "[[gnu::destructor]] static void d(void) { log_ = -1; }\n"
            "int main(void) { int was = log_; log_ = 0; return was % 251; }\n");
    CHECK(call(vm, "seen", 0) == 123);
    CHECK(cc_run(vm, 0, NULL) == 123143 % 251);
    CHECK(call(vm, "seen", 0) == -1);
    cc_free(vm);
}

static long long host_square(long long n) {
    return n * n;
}

static void host_functions_between_units(void) {
    VirtualMachine *vm = cc_new(0);
    add(vm, "int one(int unused) { return 1; }\n");
    CHECK(call(vm, "one", 0) == 1);
    cc_register_cfunc(vm, "host_square", (void *)host_square, 1, 0);
    add(vm, "long long host_square(long long);\n"
            "int sq(int n) { return (int)host_square(n); }\n");
    CHECK(call(vm, "sq", 9) == 81);
    cc_free(vm);
}

// Threads of the program run while the host adds to it.
static void beside_threads(void) {
    VirtualMachine *vm = cc_new(0);
    add(vm, "#include <threads.h>\n"
            "static volatile int stop, bad, live;\n"
            "int step(int n) { return n + 1; }\n"
            "static int worker(void *arg) {\n"
            "    while (!stop) { if (step(1) < 2) bad = 1; thrd_yield(); }\n"
            "    live--;\n"
            "    return 0;\n"
            "}\n"
            "int start(int n) {\n"
            "    for (int i = 0; i < n; i++) {\n"
            "        thrd_t t;\n"
            "        if (thrd_create(&t, worker, 0) != thrd_success) return 0;\n"
            "        thrd_detach(t);\n"
            "        live++;\n"
            "    }\n"
            "    return 1;\n"
            "}\n"
            "int finish(int unused) {\n"
            "    stop = 1;\n"
            "    while (live) thrd_yield();\n"
            "    return bad;\n"
            "}\n");
    CHECK(call(vm, "start", 3) == 1);
    for (int i = 2; i < 40; i++) {
        char src[160];
        snprintf(src, sizeof src,
                 "int step(int n) { return n + %d; }\n"
                 "int own_%d(int n) { return step(n) * 2; }\n", i, i);
        add(vm, src);
        refuse(vm, "int step(int n) { return missing; }\n", "missing");
        snprintf(src, sizeof src, "own_%d", i);
        CHECK(call(vm, src, 1) == 2 * (1 + i));
    }
    refuse(vm, "_Thread_local int mine = 3;\n", "thread-local");
    CHECK(call(vm, "finish", 0) == 0);
    cc_free(vm);
}

static void files(void) {
    char path[] = "/tmp/cccc_unit_XXXXXX";
    int  fd     = mkstemp(path);
    const char text[] = "int from_file(int n) { return base + n; }\n";
    CHECK(fd >= 0 && write(fd, text, sizeof text - 1) == sizeof text - 1);
    close(fd);
    VirtualMachine *vm = cc_new(0);
    add(vm, "int base = 30;\n");
    CHECK(cc_compile_file(vm, path) == 0);
    CHECK(call(vm, "from_file", 4) == 34);
    unlink(path);
    CHECK(cc_compile_file(vm, path) == -1 && cc_has_errors(vm));
    CHECK(call(vm, "from_file", 4) == 34);
    cc_free(vm);
}

int main(void) {
    no_main();
    units_share_a_scope(0);
    units_share_a_scope(1);
    redefinition();
    a_refused_unit_leaves_nothing();
    late_constructors();
    host_functions_between_units();
    beside_threads();
    files();
    if (failures)
        return 1;
    printf("PASS: compiling in units\n");
    return 0;
}
