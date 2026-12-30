// Comptime code in a host's program, through the public header.

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "cccc.h"

static int failures;

// `source` is refused at `line` for want of the engine.
static void refused(int at, const char *source, int line) {
    VirtualMachine *vm = cc_new(CCCC_POINTER_CHECKS);
    CcDiagnostic    d  = {0};
    if (cc_compile_string(vm, "t.c", source) != -1 ||
        !cc_get_diagnostic(vm, 0, &d) || !strstr(d.message, "comptime engine") ||
        d.line != line || !d.file || strcmp(d.file, "t.c")) {
        fprintf(stderr, "FAIL line %d: %s:%d: %s\n", at, d.file, d.line,
                d.message);
        failures++;
    }
    cc_free(vm);
}
#define REFUSED(source, line) refused(__LINE__, source, line)

#define CT "#pragma cccc comptime include <cccc/reflection.h>\n"

static VirtualMachine *vm;

static long long call(VirtualMachine *m, const char *name, int arg) {
    long long r    = -1;
    CcArgs    args = {.ints = {arg}, .nints = 1};
    int       rc   = cc_call(m, name, &args, &r, NULL);
    return rc ? -1000 - rc : r;
}

#define CHECK(x)                                                               \
    do {                                                                       \
        if (!(x)) {                                                            \
            CcDiagnostic d = {0};                                              \
            cc_get_diagnostic(vm, 0, &d);                                      \
            fprintf(stderr, "FAIL line %d: %s\n  %s:%d: %s\n", __LINE__, #x,   \
                    d.file ? d.file : "", d.line, d.message ? d.message : ""); \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static int add(const char *source) {
    return cc_compile_string(vm, "t.c", source);
}

// The compile fails with `text` in its first error, at `line` if that is not 0.
static bool fails(const char *source, const char *text, int line) {
    CcDiagnostic d = {0};
    if (add(source) != -1 || !cc_get_diagnostic(vm, 0, &d))
        return false;
    if (strstr(d.message, text) && (!line || d.line == line))
        return true;
    fprintf(stderr, "  got %s:%d: %s\n", d.file ? d.file : "", d.line,
            d.message);
    return false;
}

// Called by guest code: adds comptime code to the program that waits for it.
static long long add_inside(long long n) {
    char source[256];
    snprintf(source, sizeof source,
             "[[cccc::comptime]] Node *in%lld(void) {"
             " return MakeIntLiteral(%lld); }\n"
             "int inner%lld(int x) { return x + in%lld(); }",
             n, n * 100, n, n);
    if (add(source))
        return -1;
    char name[32];
    snprintf(name, sizeof name, "inner%lld", n);
    return call(vm, name, 1);
}

// As above, but the comptime code crashes. The caller goes on.
static long long crash_inside(long long n) {
    (void)n;
    return add("[[cccc::comptime]] Node *bad(void) {"
               " return MakeIntLiteral(*(int *)16); }\n"
               "int q(int x) { return bad(); }");
}

static void *interrupt_soon(void *arg) {
    sleep(1);
    cc_interrupt(arg);
    return NULL;
}

static void host_handler(int sig) {
    (void)sig;
    _exit(7);
}

// The host's own handler gets the host's own crash, also after comptime code
// has crashed.
static int crash_after_comptime(void) {
    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGSEGV, host_handler);
        signal(SIGBUS, host_handler);
        if (call(vm, "f", 1) != 43 || crash_inside(0) != -1 ||
            call(vm, "f", 1) != 43)
            _exit(1);
        *(volatile int *)16 = 1;
        _exit(2);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void test_engine(void) {
    vm = cc_new(CCCC_POINTER_CHECKS);
    // The first source has comptime code, and a later one uses it.
    CHECK(add(CT "[[cccc::comptime]] int twice(int n) { return n * 2; }\n"
                 "[[cccc::comptime]] Node *answer(void) {\n"
                 "    return MakeIntLiteral(twice(21)); }\n"
                 "int f(int x) { return x + answer(); }") == 0);
    CHECK(call(vm, "f", 1) == 43);
    CHECK(add("int g(int x) { return x * answer(); }") == 0);
    CHECK(call(vm, "g", 2) == 84);
    CHECK(add("[[cccc::comptime]] Node *seven(void) {"
              " return MakeIntLiteral(twice(3) + 1); }") == 0);
    CHECK(add("int h(int x) { return x + seven(); }") == 0);
    CHECK(call(vm, "h", 0) == 7);

    // An error changes nothing, comptime code included.
    CHECK(fails("int ok;\n[[cccc::comptime]] Node *bad(void) {"
                " return nope; }\n", "nope", 2));
    CHECK(fails("[[cccc::comptime]] Node *lost(void) {"
                " return MakeIntLiteral(1); }\nint z(void) { return none; }",
                "none", 2));
    CHECK(fails("int z(void) { return lost(); }", "lost", 1));
    CHECK(call(vm, "f", 1) == 43 && call(vm, "h", 0) == 7);
    CHECK(add("int z(int x) { return x + seven(); }") == 0);
    CHECK(call(vm, "z", 1) == 8);

    // Code that comptime code generates.
    CHECK(add("[[cccc::comptime]] void make(void) {\n"
              "    Obj *fn = MakeFunction(\"made\", GetType(\"int\"));\n"
              "    FnAddParam(fn, \"n\", GetType(\"int\"));\n"
              "    FnSetBody(fn, MakeReturn(MakeIntLiteral(5)));\n"
              "}\nmake();\n") == 0);
    CHECK(call(vm, "made", 1) == 5);
    CcDeclaration d = {0};
    for (int i = 0; cc_get_declaration(vm, i, &d); i++)
        if (!strcmp(d.name, "made"))
            break;
    CHECK(d.name && !strcmp(d.name, "made") && d.has_body && d.line == 6 &&
          !strcmp(d.file, "t.c"));

    // Two definitions in one source are an error, as without the engine.
    CHECK(fails("int d(int x) { return 1; }\nint d(int x) { return 2; }",
                "redefinition", 2));

    // How comptime code ends is the compile's to report.
    CHECK(fails("#pragma cccc comptime include <stdlib.h>\n"
                "[[cccc::comptime]] Node *quits(void) {"
                " exit(3); return 0; }\nint q(int x) { return quits(); }",
                "ended the program", 0));
    CHECK(fails("#pragma cccc comptime include <stdlib.h>\n"
                "[[cccc::comptime]] Node *quits(void) {"
                " abort(); return 0; }\nint q(int x) { return quits(); }",
                "ended the program", 0));
    CHECK(fails("[[cccc::comptime]] Node *bad(void) {"
                " return MakeIntLiteral(*(int *)16); }\n"
                "int q(int x) { return bad(); }",
                "bad", 0));
    CHECK(strstr(cc_fault_message(vm), "0x10"));
    CHECK(call(vm, "f", 1) == 43);
    CHECK(cc_fault_message(vm)[0] == '\0');

    // The safe set, and more on request.
    const char *env =
        "#pragma cccc comptime include <stdio.h>\n"
        "[[cccc::comptime]] Node *e(void) {\n"
        "    FILE *f = fopen(\"/dev/null\", \"r\");\n"
        "    if (f) fclose(f);\n"
        "    return MakeIntLiteral(f != 0); }\n"
        "int en(int x) { return e(); }";
    CHECK(fails(env, "cc_comptime_allow(vm, \"fs\")", 0));
    CHECK(!cc_comptime_allow(vm, "nonsense"));
    CHECK(cc_comptime_allow(vm, "fs"));
    CHECK(add(env) == 0);
    CHECK(call(vm, "en", 0) == 1);

    // While guest code waits below, and with frames of its own above.
    cc_register_cfunc(vm, "add_inside", (void *)add_inside, 1, 0);
    CHECK(add("long long add_inside(long long n);\n"
              "int outer(int n) { int keep[64];\n"
              "    for (int i = 0; i < 64; i++) keep[i] = i * n;\n"
              "    int r = (int)add_inside(n), sum = 0;\n"
              "    for (int i = 0; i < 64; i++) sum += keep[i] == i * n;\n"
              "    return r * 1000 + sum; }") == 0);
    CHECK(call(vm, "outer", 1) == 101064);
    CHECK(call(vm, "outer", 2) == 201064);
    cc_register_cfunc(vm, "crash_inside", (void *)crash_inside, 1, 0);
    CHECK(add("long long crash_inside(long long n);\n"
              "int goes_on(int n) { return (int)crash_inside(n) + 5; }") == 0);
    CHECK(call(vm, "goes_on", 1) == 4);
    CHECK(cc_fault_message(vm)[0] == '\0');

    CHECK(crash_after_comptime() == 7);

    pthread_t thread;
    pthread_create(&thread, NULL, interrupt_soon, vm);
    CHECK(fails(CT "[[cccc::comptime]] Node *spin(void) { for (;;) ; }\n"
                   "int s(int x) { return spin(); }",
                "interrupted", 3));
    pthread_join(thread, NULL);
    CHECK(call(vm, "f", 1) == 43);

    // Programs do not share comptime code.
    VirtualMachine *first = vm;
    vm = cc_new(CCCC_POINTER_CHECKS);
    CHECK(fails("int f(int x) { return answer(); }", "answer", 1));
    cc_free(vm);
    VirtualMachine *inner_vm = vm = cc_new(CCCC_POINTER_CHECKS);
    CHECK(add(CT "[[cccc::comptime]] Node *answer(void) {"
                 " return MakeIntLiteral(1); }\n"
                 "int f(int x) { return x + answer(); }") == 0);
    vm = first;
    CHECK(add("int f2(int x) { return x + answer(); }") == 0);
    vm = inner_vm;
    CHECK(add("int f2(int x) { return x + answer(); }") == 0);
    CHECK(call(first, "f2", 0) == 42 && call(inner_vm, "f2", 0) == 1);
    cc_free(inner_vm);
    CHECK(call(first, "f", 0) == 42);
    vm = first;
    CHECK(add("int f3(int x) { return x + answer(); }") == 0);
    CHECK(call(vm, "f3", 1) == 43);

    // A library header made of comptime code.
    CHECK(add("#include <cccc/derive/equality.h>\n"
              "@equals typedef struct { int x, y; } P;\n"
              "int same(int n) { P a = {1, n}, b = {1, 2};"
              " return a == b; }") == 0);
    CHECK(call(vm, "same", 2) == 1 && call(vm, "same", 3) == 0);
    cc_free(vm);
}

int main(void) {
    if (cc_enable_comptime()) {
        test_engine();
        if (!failures)
            printf("PASS with the engine\n");
        return failures != 0;
    }
    REFUSED("int a;\n[[cccc::comptime]] int sum(int n) { return n; }\n"
            "int f(int n) { return n + sum(12); }",
            2);
    REFUSED("[[cccc::comptime]] int limit = 3;", 1);
    REFUSED("@comptime int s(int n) { return n; }", 1);
    REFUSED("int a;\n#pragma cccc comptime begin\nint g(void) { return 1; }\n"
            "#pragma cccc comptime end\n",
            2);
    REFUSED("#pragma cccc shared begin\nint x;\n#pragma cccc shared end\n", 1);
    REFUSED("int a;\n#include <cccc/derive.h>\n", 2);
    REFUSED("#include \"cccc/reflection.h\"\n", 1);
    if (!failures)
        printf("PASS without the engine\n");
    return failures != 0;
}
