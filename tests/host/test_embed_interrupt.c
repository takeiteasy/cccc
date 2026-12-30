// cc_interrupt, through the public header.

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cccc.h"

static int             failures;
static VirtualMachine *vm;
static int             asked, answer;

#define CHECK(c)                                                 \
    do {                                                         \
        if (!(c)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                          \
        }                                                        \
    } while (0)

static const char program[] =
    "#include <errno.h>\n#include <pthread.h>\n#include <signal.h>\n"
    "#include <stdlib.h>\n#include <unistd.h>\n"
    "int counter, calls;\n"
    "volatile int beat, stop;\n"
    "int one(void) { return ++calls; }\n"
    "void spin(void) { for (;;); }\n"
    "void spin_count(void) { for (;;) counter++; }\n"
    "static int stuck(const void *a, const void *b) { for (;;); }\n"
    "void sort(void) { int v[] = {3, 1, 2}; qsort(v, 3, sizeof *v, stuck); }\n"
    "static void on_term(int s) { for (;;); }\n"
    "void in_handler(void) { signal(SIGTERM, on_term); raise(SIGTERM); }\n"
    "static int step(int i) { return i * 7 % 13; }\n"
    "double work(int n) {\n"
    "    double d = 0; float f = 0; long s = 0;\n"
    "    for (int i = 0; i < n; i++) {\n"
    "        errno = i & 63;\n"
    "        s += step(i); d += s * 0.5; f = f * 0.5f + step(i + 1);\n"
    "        if (errno != (i & 63)) return -1;\n"
    "    }\n"
    "    return d + f + s;\n"
    "}\n"
    "static void *beating(void *p) {\n"
    "    while (!stop) { beat++; usleep(1000); }\n"
    "    return 0;\n"
    "}\n"
    "static pthread_t thread;\n"
    "void start_thread(void) { pthread_create(&thread, 0, beating, 0);"
    " while (!beat) usleep(100); }\n"
    "int join_thread(void) { stop = 1; pthread_join(thread, 0); return beat; }\n"
    "static void *busy(void *p) { for (;;); }\n"
    "void behind_thread(void) {\n"
    "    pthread_create(&thread, 0, busy, 0);\n"
    "    usleep(1000); for (;;);\n"
    "}\n"
    "void nap(void) { sleep(20); for (;;); }\n"
    "extern int host_inner(void);\n"
    "int outer(void) { return host_inner() + 100; }\n";

static long long inner_status;
static long long host_inner(void) {
    long long ret = 0;
    inner_status  = cc_call(vm, "spin", NULL, &ret, NULL);
    return 5;
}

static int ask(VirtualMachine *v, void *user) {
    CHECK(v == vm && user == &answer);
    asked++;
    errno = 99;
    return answer;
}

static int ask_with_calls(VirtualMachine *v, void *user) {
    (void)user;
    long long ret = 0;
    CHECK(cc_call(v, "one", NULL, &ret, NULL) == 0 && ret == 1);
    CHECK(cc_compile_string(v, "late", "int late(void) { return 8; }") == 0);
    CHECK(cc_call(v, "late", NULL, &ret, NULL) == 0 && ret == 8);
    return 1;
}

static void *interrupt_soon(void *target) {
    usleep(50000);
    cc_interrupt(target);
    return NULL;
}

static void *signal_soon(void *main_thread) {
    usleep(50000);
    pthread_kill(*(pthread_t *)main_thread, SIGINT);
    return NULL;
}

static int call(const char *name) {
    return cc_call(vm, name, NULL, NULL, NULL);
}

static int interrupted(const char *name) {
    pthread_t t;
    pthread_create(&t, NULL, interrupt_soon, vm);
    int rc = call(name);
    pthread_join(t, NULL);
    return rc;
}

static int signalled(const char *name) {
    pthread_t t, self = pthread_self();
    pthread_create(&t, NULL, signal_soon, &self);
    int rc = call(name);
    pthread_join(t, NULL);
    return rc;
}

static bool usable(void) {
    long long before = 0, after = 0;
    return cc_call(vm, "one", NULL, &before, NULL) == 0 &&
           cc_call(vm, "one", NULL, &after, NULL) == 0 && after == before + 1;
}

static void start(void) {
    vm = cc_new(0);
    cc_register_cfunc(vm, "host_inner", (void *)host_inner, 0, 0);
    if (cc_compile_string(vm, "program", program) != 0) {
        cc_print_all_errors(vm);
        exit(1);
    }
}

static _Atomic int storming;
static void        *storm(void *arg) {
    (void)arg;
    while (storming) {
        cc_interrupt(vm);
        usleep(20);
    }
    return NULL;
}

static void *other_vm(void *arg) {
    (void)arg;
    VirtualMachine *v = cc_new(0);
    cc_compile_string(v, "other",
                      "int busy(int n) { int s = 0; while (n--) s += n & 3;"
                      " return s; }");
    CcArgs    args = {.ints = {30000000}, .nints = 1};
    long long ret  = 0;
    int       rc   = cc_call(v, "busy", &args, &ret, NULL);
    cc_free(v);
    return (void *)(long)(rc == 0 && ret == 45000000);
}

static int  seen_by_host;
static void host_handler(int sig) {
    (void)sig;
    seen_by_host++;
}

int main(void) {
    // Without a handler the call ends, wherever it is.
    start();
    cc_interrupt(NULL);
    cc_interrupt(vm); // no call runs
    CHECK(usable());
    const char *ends[] = {"spin", "spin_count", "sort", "in_handler"};
    for (int i = 0; i < 4; i++) {
        CHECK(interrupted(ends[i]) == CC_CALL_INTERRUPTED);
        CHECK(usable());
    }
    CHECK(!*cc_fault_message(vm));

    // Only the inner call of a nested pair.
    long long ret = 0;
    pthread_t t;
    pthread_create(&t, NULL, interrupt_soon, vm);
    CHECK(cc_call(vm, "outer", NULL, &ret, NULL) == 0 && ret == 105);
    pthread_join(t, NULL);
    CHECK(inner_status == CC_CALL_INTERRUPTED);

    // Guest threads go on.
    CHECK(call("start_thread") == 0);
    CHECK(interrupted("spin") == CC_CALL_INTERRUPTED);
    CHECK(cc_call(vm, "join_thread", NULL, &ret, NULL) == 0 && ret > 0);
    CHECK(interrupted("behind_thread") == CC_CALL_INTERRUPTED);
    CHECK(usable()); // with the thread still spinning
    CHECK(cc_compile_string(vm, "more", "int more(void) { return 6; }") == 0);
    cc_free(vm);

    // A handler that ends the call after using the program.
    start();
    cc_set_interrupt_handler(vm, ask_with_calls, NULL);
    CHECK(interrupted("spin_count") == CC_CALL_INTERRUPTED);
    CHECK(usable());

    // One that goes on, very often.
    CcArgs args   = {.ints = {300000}, .nints = 1};
    double calm   = 0, stormy = 0;
    CHECK(cc_call(vm, "work", &args, NULL, &calm) == 0);
    cc_set_interrupt_handler(vm, ask, &answer);
    storming = 1;
    pthread_create(&t, NULL, storm, NULL);
    CHECK(cc_call(vm, "work", &args, NULL, &stormy) == 0);
    storming = 0;
    pthread_join(t, NULL);
    CHECK(calm == stormy && calm > 0 && asked > 100);
    cc_set_interrupt_handler(vm, NULL, NULL);

    // Another VM that polls all the time does not swallow the request.
    pthread_create(&t, NULL, other_vm, NULL);
    for (int i = 0; i < 5; i++)
        CHECK(interrupted("spin") == CC_CALL_INTERRUPTED);
    void *fine = NULL;
    pthread_join(t, &fine);
    CHECK(fine);

    // A signal, which the host's own handler sees too.
    signal(SIGINT, host_handler);
    CHECK(cc_interrupt_on_signal(SIGINT) == 0);
    CHECK(cc_interrupt_on_signal(SIGINT) == 0);
    CHECK(signalled("spin") == CC_CALL_INTERRUPTED && seen_by_host == 1);
    raise(SIGINT);
    CHECK(seen_by_host == 2 && usable());
    cc_free(vm);

    // A sleeping program wakes for a handler without SA_RESTART.
    struct sigaction act = {.sa_handler = host_handler};
    sigaction(SIGINT, &act, NULL);
    CHECK(cc_interrupt_on_signal(SIGINT) == 0);
    start();
    CHECK(signalled("nap") == CC_CALL_INTERRUPTED);
    cc_free(vm);

    // In a constructor, and in main.
    vm = cc_new(0);
    CHECK(cc_compile_string(
              vm, "c",
              "int n; __attribute__((constructor)) static void c(void)"
              " { while (!n); } int f(void) { return 3; }") == 0);
    CHECK(interrupted("f") == CC_CALL_INTERRUPTED);
    cc_free(vm);
    vm = cc_new(0);
    CHECK(cc_compile_string(vm, "m", "int main(void) { for (;;); }") == 0);
    pthread_create(&t, NULL, interrupt_soon, vm);
    CHECK(cc_run(vm, 0, NULL) == 130);
    pthread_join(t, NULL);
    cc_free(vm);

    if (failures)
        return 1;
    printf("PASS: interrupting guest code\n");
    return 0;
}
