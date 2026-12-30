// Host side of core_minimal.sh: what a minimal core library refuses and what
// it still runs.
#include <stdio.h>

#include "cccc.h"

static int check(int ok, const char *what) {
    if (!ok)
        fprintf(stderr, "FAIL: %s\n", what);
    return ok;
}

int main(void) {
    int ok = 1;
    ok &= check(cc_new(CCCC_ENABLE_DEBUGGER) == NULL, "debugger refused");
    ok &= check(cc_new(CCCC_BOUNDS_CHECKS) == NULL, "safety refused");

    VirtualMachine *vm = cc_new(0);
    ok &= check(vm != NULL, "plain VM");
    if (!vm)
        return 1;
    ok &= check(cc_compile_string(vm, "pragma.c",
                                  "#pragma cccc config(bounds)\n"
                                  "int main(void) { return 0; }\n") != 0,
                "safety pragma refused");
    cc_free(vm);

    vm = cc_new(0);
    ok &= check(cc_compile_string(vm, "ok.c",
                                  "int main(void) { return 42; }\n") == 0,
                "plain program compiles");
    char *argv[] = {"ok", NULL};
    ok &= check(cc_run(vm, 1, argv) == 42, "plain program runs");
    long long ret = 0;
    ok &= check(cc_compile_string(vm, "more.c",
                                  "#include <stdlib.h>\n"
                                  "int two(void) { return main() / 21; }\n"
                                  "void leave(void) { exit(two()); }\n") == 0,
                "a second unit compiles");
    ok &= check(cc_compile_string(vm, "bad.c", "int two(void) { return x; }") ==
                        -1 &&
                    cc_diagnostic_count(vm) == 1,
                "a bad unit is refused");
    ok &= check(cc_call(vm, "two", NULL, &ret, NULL) == 0 && ret == 2,
                "the second unit runs");
    ok &= check(cc_call(vm, "leave", NULL, &ret, NULL) == CC_CALL_EXITED &&
                    ret == 2,
                "exit returns to the host");
    cc_free(vm);
    return ok ? 0 : 1;
}
