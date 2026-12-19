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
    cc_free(vm);
    return ok ? 0 : 1;
}
