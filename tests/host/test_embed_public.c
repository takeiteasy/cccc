// Embeds the compiler through the public header alone: no struct layout, no
// internal header.

#include <stdio.h>

#include "cccc.h"

static long long host_add(long long a, long long b) {
    return a + b;
}

int main(void) {
    VirtualMachine *vm = cc_new(0);
    if (!vm) {
        fprintf(stderr, "cc_new failed\n");
        return 1;
    }
    cc_register_cfunc(vm, "host_add", (void *)host_add, 2, 0);
    int rc = cc_compile_string(vm, "embed.c",
                               "#pragma cccc emit begin\n"
                               "#define RECORDED 1\n"
                               "long long host_add(long long, long long);\n"
                               "#pragma cccc emit end\n"
                               "int main(void) { return (int)host_add(40, 2); }\n");
    if (rc != 0) {
        cc_print_all_errors(vm);
        cc_free(vm);
        return 1;
    }
    int ret = cc_run(vm, 0, NULL);
    cc_free(vm);
    if (ret != 42) {
        fprintf(stderr, "FAIL: guest returned %d, expected 42\n", ret);
        return 1;
    }
    const char *bad[] = {
        "int main(void) { return 1 +; }\n",
        "int missing(void);\nint main(void) { return missing(); }\n",
        "char big[0x7fffffff][0x7fffffff];\nint main(void) { return 0; }\n",
    };
    for (int i = 0; i < 3; i++) {
        VirtualMachine *bvm = cc_new(0);
        if (!bvm || cc_compile_string(bvm, "bad.c", bad[i]) != -1) {
            fprintf(stderr, "FAIL: bad source %d did not return -1\n", i);
            return 1;
        }
        cc_free(bvm);
    }
    printf("PASS: compiled and ran a string through the public header\n");
    return 0;
}
