// Embeds the compiler: compiles a C file, registers a host function the
// guest calls, and calls guest functions by name. Uses only "cccc.h".

#include <stdio.h>

#include "cccc.h"

static void log_score(const char *who, double score) {
    printf("host: %s scored %.1f\n", who, score);
}

int main(int argc, char **argv) {
    const char *script = argc > 1 ? argv[1] : "examples/embed_script.c";

    VirtualMachine *vm = cc_new(0);
    if (!vm)
        return 1;
    cc_register_cfunc(vm, "log_score", (void *)log_score, 2, 0);
    if (cc_compile_file(vm, script) != 0) {
        cc_print_all_errors(vm);
        cc_free(vm);
        return 1;
    }

    const char *names[] = {"ann", "bob"};
    double      scores[] = {80.0, 91.0};
    for (int i = 0; i < 2; i++) {
        // The guest only hands the host string back, never reads it.
        CcArgs a = {.ints = {(long long)names[i]}, .nints = 1,
                    .flts = {scores[i]}, .nflts = 1};
        if (cc_call(vm, "add_score", &a, NULL, NULL) != 0) {
            fprintf(stderr, "add_score failed\n");
            cc_free(vm);
            return 1;
        }
    }

    double avg = 0;
    if (cc_call(vm, "average", NULL, NULL, &avg) != 0) {
        cc_free(vm);
        return 1;
    }
    printf("host: average %.2f\n", avg);

    // More C for the same program: it sees what the script defined.
    double doubled = 0;
    if (cc_compile_string(vm, "more.c",
                          "double doubled(void) { return average() * 2; }") !=
            0 ||
        cc_call(vm, "doubled", NULL, NULL, &doubled) != 0) {
        cc_print_all_errors(vm);
        cc_free(vm);
        return 1;
    }
    printf("host: doubled %.2f\n", doubled);
    cc_free(vm);
    return avg == 85.5 && doubled == 171.0 ? 0 : 1;
}
