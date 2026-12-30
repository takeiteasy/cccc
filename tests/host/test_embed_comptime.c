// Comptime code in a host's program, through the public header.

#include <stdio.h>
#include <string.h>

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

int main(void) {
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
        printf("PASS\n");
    return failures != 0;
}
