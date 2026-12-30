// Host side of core_shared.sh: loads the library as a foreign-function
// interface does, and uses it through dlsym alone.
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#include "cccc.h"

#define USE(name)                                              \
    __typeof__(name) *p_##name = (__typeof__(name) *)dlsym(lib, #name); \
    if (!p_##name)                                             \
        return fprintf(stderr, "FAIL: no %s\n", #name), 1

static int check(int ok, const char *what) {
    if (!ok)
        fprintf(stderr, "FAIL: %s\n", what);
    return ok;
}

static long long host_add(long long a, long long b) {
    return a + b;
}

int main(int argc, char **argv) {
    void *lib = argc > 1 ? dlopen(argv[1], RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!lib)
        return fprintf(stderr, "FAIL: %s\n", dlerror()), 1;
    USE(cc_new);
    USE(cc_free);
    USE(cc_compile_string);
    USE(cc_get_diagnostic);
    USE(cc_register_cfunc);
    USE(cc_call);
    USE(cc_enable_comptime);

    if (p_cc_enable_comptime() != (argc > 2))
        return fprintf(stderr, "FAIL: the comptime engine\n"), 1;
    int             ok = 1;
    long long       ret = 0;
    CcDiagnostic    d = {0};
    VirtualMachine *vm = p_cc_new(0);
    p_cc_register_cfunc(vm, "host_add", (void *)host_add, 2, 0);
    ok &= check(p_cc_compile_string(vm, "a.c",
                                    "#include <stdio.h>\n"
                                    "long long host_add(long long, long long);\n"
                                    "int f(void) {\n"
                                    "    char b[8];\n"
                                    "    snprintf(b, sizeof b, \"%d\", 40);\n"
                                    "    return (int)host_add(b[0] - '0', 38);\n"
                                    "}\n") == 0,
                "a unit with a bundled header compiles");
    ok &= check(p_cc_call(vm, "f", NULL, &ret, NULL) == 0 && ret == 42,
                "it runs, calling the C library and the host");
    // Fatal errors go through the core's error(), a name glibc has too.
    ok &= check(p_cc_compile_string(vm, "b.c", "int g(void) { return 1 +; }") ==
                        -1 &&
                    p_cc_get_diagnostic(vm, 0, &d) &&
                    strstr(d.message, "expected"),
                "a syntax error comes back");
    ok &= check(p_cc_compile_string(vm, "c.c", "#include \"none.h\"\n") == -1,
                "a missing header comes back");
    ok &= check(p_cc_call(vm, "f", NULL, &ret, NULL) == 0 && ret == 42,
                "the program still runs");
    if (argc > 2)
        ok &= check(
            p_cc_compile_string(
                vm, "d.c",
                "#pragma cccc comptime include <cccc/reflection.h>\n"
                "[[cccc::comptime]] Node *n(void) {"
                " return MakeIntLiteral(7); }\n"
                "int seven(void) { return n(); }\n") == 0 &&
                p_cc_call(vm, "seven", NULL, &ret, NULL) == 0 && ret == 7,
            "comptime code runs");
    p_cc_free(vm);
    return ok ? 0 : 1;
}
