// A program written as C for another compiler, through the public header.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cccc.h"

static int  failures;
static char dir[] = "/tmp/cccc-native.XXXXXX";

#define CHECK(c)                                                 \
    do {                                                         \
        if (!(c)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                          \
        }                                                        \
    } while (0)

static const char *in_dir(const char *file) {
    static char path[4][200];
    static int  n;
    n = (n + 1) % 4;
    snprintf(path[n], sizeof path[n], "%s/%s", dir, file);
    return path[n];
}

static bool reported(VirtualMachine *vm, const char *message) {
    CcDiagnostic d;
    for (int i = 0; cc_get_diagnostic(vm, i, &d); i++)
        if (!d.severity && strstr(d.message, message))
            return true;
    return false;
}

static VirtualMachine *native_vm(void) {
    VirtualMachine *vm = cc_new(0);
    cc_set_native_output(vm);
    return vm;
}

static bool has_flag(VirtualMachine *vm, const char *flag) {
    for (int i = 0; cc_native_flag(vm, i); i++)
        if (!strcmp(cc_native_flag(vm, i), flag))
            return true;
    return false;
}

// Builds `source` with a driver that prints what `call` gives, and compares.
static bool gives(const char *source, const char *call, const char *expected) {
    VirtualMachine *vm = native_vm();
    bool            ok = cc_compile_string(vm, "unit.c", source) == 0 &&
              cc_write_native_c(vm, in_dir("unit.c")) == 0;
    if (!ok) {
        cc_print_all_errors(vm);
        cc_free(vm);
        return false;
    }
    FILE *f = fopen(in_dir("main.c"), "w");
    fprintf(f, "#include <stdio.h>\n#include <stdlib.h>\nlong long run(int);\n"
               "void on_zero(int mod, long long value) {\n"
               "    printf(\"zero %%d %%lld\\n\", mod, value); exit(0); }\n"
               "int main(void) { printf(\"%%lld\\n\", (long long)%s); }\n", call);
    fclose(f);
    static char cmd[4000];
    const char *cc = getenv("CC");
    snprintf(cmd, sizeof cmd, "%s -O1 -D__CCCC_DIV_BY_ZERO=on_zero -o %s",
             cc ? cc : "cc", in_dir("app"));
    for (int i = 0; cc_native_flag(vm, i); i++) {
        strcat(cmd, " ");
        strcat(cmd, cc_native_flag(vm, i));
    }
    // Libraries go after what uses them.
    const char *atomic = has_flag(vm, "-latomic") ? " -latomic" : "";
    snprintf(cmd + strlen(cmd), 600, " %s %s%s -lm -pthread && %s",
             in_dir("unit.c"), in_dir("main.c"), atomic, in_dir("app"));
    char  out[200] = "";
    FILE *p        = popen(cmd, "r");
    if (!fgets(out, sizeof out, p))
        out[0] = 0;
    pclose(p);
    out[strcspn(out, "\n")] = 0;
    cc_free(vm);
    if (!strcmp(out, expected))
        return true;
    fprintf(stderr, "got '%s', not '%s'\n", out, expected);
    return false;
}

int main(void) {
    if (!mkdtemp(dir))
        return 2;
    bool comptime = cc_enable_comptime();

    // Headers, their macros and errno come from the host.
    CHECK(gives("#line 7 \"app.lisp\"\n"
                "#include <errno.h>\n#include <string.h>\n#include <stdlib.h>\n"
                "#line 9 \"app.lisp\"\n"
                "#define TWICE(x) ((x) * 2)\n"
                "static int calls = 3;\n"
                "static int helper(int n);\n"
                "long long run(int n) {\n"
                "    errno = ERANGE;\n"
                "    char *s = strdup(\"four\");\n"
                "    int r = TWICE(helper(n)) + (int)strlen(s) + (errno == ERANGE);\n"
                "    free(s);\n"
                "    return r + ++calls;\n"
                "}\n"
                "static int helper(int n) { return n + 1; }\n",
                "run(4)", "19"));
    // The VM's meaning: a signed char, and an overflow that wraps.
    CHECK(gives("long long run(int n) { char c = (char)200;\n"
                "  int big = 2147483647; return (c < 0) + (big + n < 0); }",
                "run(1)", "2"));
    CHECK(gives("long long run(int n) { return 7 / n; }", "run(0)", "zero 0 7"));
    CHECK(gives("long long run(int n) { return 7 % n; }", "run(0)", "zero 1 7"));
    // An atomic that the processor does not have.
    CHECK(gives("struct big { long a[6]; };\nstatic _Atomic struct big b;\n"
                "long long run(int n) { struct big c = b; c.a[5] = n; b = c;\n"
                "  c = b; return c.a[5]; }",
                "run(5)", "5"));
    CHECK(!comptime ||
          gives("#include <cccc/derive/equality.h>\n"
                "@equals typedef struct { int x, y; } Point;\n"
                "long long run(int n) { Point a = {1, n}, b = {1, 2};\n"
                "  return a == b; }",
                "run(2) * 10 + run(3)", "10"));

    VirtualMachine *vm = native_vm();
    cc_include(vm, "/some/where");
    cc_include_after(vm, "/later");
    CHECK(cc_native_flag(vm, 0) == NULL);
    CHECK(cc_write_native_c(vm, in_dir("none.c")) == -1);
    CHECK(reported(vm, "no program"));
    CHECK(cc_compile_string(vm, "a.c", "int one(void) { return 1; }") == 0);
    CHECK(has_flag(vm, "-fwrapv"));
    CHECK(has_flag(vm, "-I/some/where"));
    CHECK(has_flag(vm, "-idirafter/later"));
    CHECK(cc_native_flag(vm, -1) == NULL);
    long long ret;
    CHECK(cc_call(vm, "one", NULL, &ret, NULL) == -1);
    CHECK(cc_run(vm, 0, NULL) == -1);
    CHECK(cc_write_native_c(vm, in_dir("no/such/dir.c")) == -1);
    CHECK(reported(vm, "cannot write"));
    CHECK(cc_compile_string(vm, "b.c", "int two(void) { return 2; }") == -1);
    CHECK(reported(vm, "has one source"));
    CHECK(cc_write_native_c(vm, in_dir("one.c")) == 0);
    cc_free(vm);

    vm = native_vm();
    CHECK(cc_compile_string(vm, "a.c", "int one(void) { return x; }") == -1);
    CHECK(cc_write_native_c(vm, in_dir("bad.c")) == -1);
    CHECK(access(in_dir("bad.c"), F_OK) != 0);
    cc_free(vm);

    vm = cc_new(0);
    CHECK(cc_compile_string(vm, "a.c", "int one(void) { return 1; }") == 0);
    CHECK(cc_write_native_c(vm, in_dir("late.c")) == -1);
    CHECK(reported(vm, "cc_set_native_output"));
    CHECK(cc_native_flag(vm, 0) == NULL);
    CHECK(cc_call(vm, "one", NULL, &ret, NULL) == 0 && ret == 1);
    cc_free(vm);

    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -r %s", dir);
    CHECK(system(cmd) == 0);
    if (failures)
        return 1;
    printf("PASS: a host's program written as C\n");
    return 0;
}
