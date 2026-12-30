// What went wrong in a compile or a call, read through the public header alone.

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "cccc.h"

static int failures;

#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);  \
            failures++;                                           \
        }                                                         \
    } while (0)

// The first error of compiling `source` holds `text`, at `line`:`column`.
static void refused(const char *source, const char *text, int line,
                    int column) {
    VirtualMachine *vm = cc_new(0);
    CHECK(cc_compile_string(vm, "bad.c", source) == -1);
    CHECK(cc_has_errors(vm) && cc_diagnostic_count(vm) >= 1);
    CcDiagnostic d = {0};
    CHECK(cc_get_diagnostic(vm, 0, &d));
    if (!d.message || !strstr(d.message, text) || strchr(d.message, '\n') ||
        d.severity || d.line != line || (column && d.column != column) ||
        (line && (!d.file || strcmp(d.file, "bad.c")))) {
        fprintf(stderr, "FAIL: '%s' gave '%s' at %s:%d:%d\n", source,
                d.message ? d.message : "nothing", d.file ? d.file : "-",
                d.line, d.column);
        failures++;
    }
    CHECK(!cc_get_diagnostic(vm, cc_diagnostic_count(vm), &d));
    CHECK(!cc_get_diagnostic(vm, -1, &d));

    // Nothing of a failed compile runs, and nothing can be added to it.
    long long ret = 0;
    CHECK(cc_call(vm, "f", NULL, &ret, NULL) == -1);
    CHECK(cc_call(vm, "main", NULL, &ret, NULL) == -1);
    CHECK(cc_run(vm, 0, NULL) == -1);
    CHECK(cc_compile_string(vm, "more.c", "int main(void) { return 0; }\n") ==
          -1);
    CHECK(cc_get_diagnostic(vm, 0, &d) && strstr(d.message, "earlier"));
    cc_free(vm);
}

static void compile_errors(void) {
    refused("int f(void) {\n    return 1 +;\n}\n"
            "int main(void) { return 0; }\n", "expected", 2, 15);
    refused("int g(void);\nint f(void) { return g(); }\n"
            "int main(void) { return 0; }\n", "undefined function: g", 2, 0);
    refused("int f(void) { return 1; }\n#include \"not_there.h\"\n"
            "int main(void) { return 0; }\n", "not_there.h", 2, 0);
    refused("int f(void) { return nope; }\nint main(void) { return 0; }\n",
            "nope", 1, 22);
}

static void warnings_are_not_errors(void) {
    VirtualMachine *vm = cc_new(0);
    CHECK(cc_compile_string(vm, "warn.c",
                            "int main(void) { return 0; }\n"
                            "int f(void) { return 1 / 0; }\n") == 0);
    CcDiagnostic d;
    CHECK(!cc_has_errors(vm) && cc_diagnostic_count(vm) == 1);
    CHECK(cc_get_diagnostic(vm, 0, &d) && d.severity == 1 && d.line == 2);
    cc_free(vm);
}

static void calls_to_declared_functions(void) {
    VirtualMachine *vm = cc_new(0);
    CHECK(cc_compile_string(vm, "decl.c",
                            "int elsewhere(void);\n"
                            "int main(void) { return 0; }\n") == 0);
    CHECK(cc_call(vm, "elsewhere", NULL, NULL, NULL) == -1);
    cc_free(vm);
}

static void fault_text(void) {
    VirtualMachine *vm = cc_new(0);
    CHECK(cc_compile_string(vm, "fault.c",
                            "static volatile int zero;\n"
                            "int divide(void) { return 1 / zero; }\n"
                            "int trap(void) { __builtin_trap(); }\n"
                            "int deep(int n) { return deep(n + 1) + 1; }\n"
                            "int fine(void) { return 5; }\n"
                            "int main(void) { return divide(); }\n") == 0);
    long long ret = 0;
    CHECK(!*cc_fault_message(vm));
    CHECK(cc_call(vm, "divide", NULL, &ret, NULL) == -1);
    CHECK(strstr(cc_fault_message(vm), "DIVISION BY ZERO"));
    CHECK(cc_call(vm, "trap", NULL, &ret, NULL) == -1);
    CHECK(strstr(cc_fault_message(vm), "trap") &&
          !strstr(cc_fault_message(vm), "DIVISION"));
    CHECK(cc_call(vm, "deep", NULL, &ret, NULL) == -1);
    CHECK(strstr(cc_fault_message(vm), "STACK OVERFLOW"));
    CHECK(cc_call(vm, "fine", NULL, &ret, NULL) == 0 && ret == 5);
    CHECK(!*cc_fault_message(vm));
    CHECK(cc_run(vm, 0, NULL) == -1);
    CHECK(strstr(cc_fault_message(vm), "DIVISION BY ZERO"));
    cc_free(vm);
}

int main(void) {
    // None of it may reach the host's own output.
    FILE *out = tmpfile();
    int   saved = dup(1);
    fflush(stdout);
    dup2(fileno(out), 1);
    compile_errors();
    warnings_are_not_errors();
    calls_to_declared_functions();
    fault_text();
    fflush(stdout);
    dup2(saved, 1);
    fseek(out, 0, SEEK_END);
    CHECK(ftell(out) == 0);
    fclose(out);

    if (failures)
        return 1;
    printf("PASS: embedding errors\n");
    return 0;
}
