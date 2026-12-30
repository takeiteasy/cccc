// Guest code that ends itself, with exit() and its relatives, gives control
// back to the host. Uses the public header alone.

#include <stdio.h>
#include <string.h>

#include "cccc.h"

static int failures;

#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);  \
            failures++;                                           \
        }                                                         \
    } while (0)

static char events[64];

static void event(long long c) {
    size_t n = strlen(events);
    if (n + 1 < sizeof events)
        events[n] = (char)c, events[n + 1] = 0;
}

static VirtualMachine *compiled(const char *source) {
    VirtualMachine *vm = cc_new(0);
    cc_register_cfunc(vm, "event", (void *)event, 1, 0);
    if (cc_compile_string(vm, "exit.c", source) != 0) {
        cc_print_all_errors(vm);
        failures++;
    }
    events[0] = 0;
    return vm;
}

static const char ways[] =
    "#include <assert.h>\n"
    "#include <stdlib.h>\n"
    "#include <threads.h>\n"
    "void event(long long);\n"
    "static int calls;\n"
    "static void bye(void) { event('a'); }\n"
    "static void quick_bye(void) { event('q'); }\n"
    "[[gnu::constructor]] static void up(void) { event('c'); }\n"
    "[[gnu::destructor]] static void down(void) { event('d'); }\n"
    "static int order(const void *a, const void *b) { exit(6); }\n"
    "static int work(void *arg) { exit(7); }\n"
    "static void leave(int way) {\n"
    "    int v[2] = {2, 1};\n"
    "    thrd_t t;\n"
    "    calls++;\n"
    "    switch (way) {\n"
    "    case 0: exit(3);\n"
    "    case 1: _Exit(4);\n"
    "    case 2: quick_exit(5);\n"
    "    case 3: abort();\n"
    "    case 4: assert(way == 0);\n"
    "    case 5: qsort(v, 2, sizeof *v, order); break;\n"
    "    case 6: thrd_create(&t, work, 0); thrd_join(t, 0); break;\n"
    "    case 7: thrd_create(&t, work, 0); for (;;) thrd_yield();\n"
    "    default: return;\n"
    "    }\n"
    "    event('!');\n"
    "}\n"
    "int call(int way) { leave(way); return 100; }\n"
    "int count(void) { return calls; }\n"
    "int hook(void) { atexit(bye); at_quick_exit(quick_bye); return 0; }\n"
    "int main(int argc, char **argv) { hook(); leave(argc); return 9; }\n";

static const int statuses[] = {3, 4, 5, 134, 134, 6, 7, 7};

static void from_calls(void) {
    VirtualMachine *vm  = compiled(ways);
    long long       ret = -1;
    CHECK(cc_call(vm, "hook", NULL, &ret, NULL) == 0);
    for (int i = 0; i < 8; i++) {
        CcArgs a = {.ints = {i}, .nints = 1};
        CHECK(cc_call(vm, "call", &a, &ret, NULL) == CC_CALL_EXITED);
        CHECK(ret == statuses[i]);
        CHECK(cc_call(vm, "call", &a, NULL, NULL) == CC_CALL_EXITED);
        // The VM goes on, with its state as it was.
        CHECK(cc_call(vm, "count", NULL, &ret, NULL) == 0 && ret == 2 * i + 2);
    }
    CcArgs none = {.ints = {99}, .nints = 1};
    CHECK(cc_call(vm, "call", &none, &ret, NULL) == 0 && ret == 100);
    CHECK(!strcmp(events, "c"));
    cc_free(vm);
}

static void from_runs(void) {
    static const char *const seen[] = {"cad", "c", "cq", "c",
                                       "c",   "cad", "cad", "cad"};
    for (int i = 0; i < 8; i++) {
        VirtualMachine *vm = compiled(ways);
        for (int again = 0; again < 2; again++) {
            events[0]  = 0;
            int status = cc_run(vm, i, NULL);
            if (status != statuses[i] ||
                (!again && strcmp(events, seen[i]))) {
                fprintf(stderr, "FAIL: way %d, run %d: %d '%s'\n", i, again,
                        status, events);
                failures++;
            }
        }
        cc_free(vm);
    }
    VirtualMachine *vm = compiled(ways);
    CHECK(cc_run(vm, 99, NULL) == 9 && !strcmp(events, "cad"));
    cc_free(vm);
}

// exit() while the program starts or ends.
static void from_the_edges(void) {
    VirtualMachine *vm = compiled(
        "#include <stdlib.h>\n"
        "void event(long long);\n"
        "[[gnu::constructor(101)]] static void one(void) { exit(11); }\n"
        "[[gnu::constructor(102)]] static void two(void) { event('2'); }\n"
        "[[gnu::destructor]] static void down(void) { event('d'); }\n"
        "int five(void) { return 5; }\n"
        "int main(void) { event('m'); return 0; }\n");
    CHECK(cc_run(vm, 0, NULL) == 11 && !strcmp(events, "d"));
    cc_free(vm);

    vm = compiled("#include <stdlib.h>\n"
                  "[[gnu::constructor]] static void one(void) { exit(11); }\n"
                  "int five(void) { return 5; }\n"
                  "int main(void) { return 0; }\n");
    long long ret = 0;
    CHECK(cc_call(vm, "five", NULL, &ret, NULL) == CC_CALL_EXITED && ret == 11);
    CHECK(cc_call(vm, "five", NULL, &ret, NULL) == 0 && ret == 5);
    cc_free(vm);

    static const char *const how[] = {"exit", "_Exit"};
    static const char *const seen[] = {"xad", "x"};
    for (int i = 0; i < 2; i++) {
        char src[600];
        snprintf(src, sizeof src,
                 "#include <stdlib.h>\n"
                 "void event(long long);\n"
                 "static void first(void) { event('a'); }\n"
                 "static void second(void) { event('x'); %s(12); }\n"
                 "[[gnu::destructor]] static void down(void) { event('d'); }\n"
                 "int main(int n, char **v) {\n"
                 "    atexit(first);\n"
                 "    atexit(second);\n"
                 "    if (n) exit(1);\n"
                 "    return 0;\n"
                 "}\n",
                 how[i]);
        for (int n = 0; n < 2; n++) {
            vm = compiled(src);
            CHECK(cc_run(vm, n, NULL) == 12 && !strcmp(events, seen[i]));
            cc_free(vm);
        }
    }

    vm = compiled("#include <stdlib.h>\n"
                  "void event(long long);\n"
                  "[[gnu::destructor(102)]] static void a(void) {\n"
                  "    event('a');\n"
                  "    exit(13);\n"
                  "}\n"
                  "[[gnu::destructor(101)]] static void b(void) { event('b'); }\n"
                  "int main(void) { return 0; }\n");
    CHECK(cc_run(vm, 0, NULL) == 13 && !strcmp(events, "a"));
    cc_free(vm);
}

// A fault in one call does not change the status of a later exit.
static void after_a_fault(void) {
    VirtualMachine *vm = compiled("#include <stdlib.h>\n"
                                  "int bad(void) { __builtin_trap(); }\n"
                                  "int leave(void) { exit(3); }\n"
                                  "int main(void) { return 0; }\n");
    long long ret = 0;
    CHECK(cc_call(vm, "bad", NULL, &ret, NULL) == -1);
    CHECK(cc_call(vm, "leave", NULL, &ret, NULL) == CC_CALL_EXITED && ret == 3);
    CHECK(cc_run(vm, 0, NULL) == 0);
    cc_free(vm);
}

int main(void) {
    from_calls();
    from_runs();
    from_the_edges();
    after_a_fault();
    if (failures)
        return 1;
    printf("PASS: exit in guest code\n");
    return 0;
}
