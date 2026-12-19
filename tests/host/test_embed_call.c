// Calls compiled functions by name through the public header alone.

#include <stdio.h>
#include <string.h>

#include "cccc.h"

static int failures;

#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);  \
            failures++;                                           \
        }                                                         \
    } while (0)

int main(void) {
    VirtualMachine *vm = cc_new(0);
    CHECK(vm);
    int rc = cc_compile_string(
        vm, "call.c",
        "int counter = 5;\n"
        "[[gnu::constructor]] void init(void) { counter = 100; }\n"
        "int add(int a, int b) { return a + b + counter; }\n"
        "double scale(double x, int k) { return x * k; }\n"
        "int doubled(float x) { return (int)(x * 2); }\n"
        "long ten(long a, long b, long c, long d, long e, long f, long g,\n"
        "         long h, long i, long j) {\n"
        "    return a + 2*b + 3*c + 4*d + 5*e + 6*f + 7*g + 8*h + 9*i + 10*j;\n"
        "}\n"
        "int main(void) { return 0; }\n");
    if (rc != 0) {
        cc_print_all_errors(vm);
        return 1;
    }

    long long ret  = 0;
    double    fret = 0;
    CcArgs    a    = {.ints = {40, 2}, .nints = 2};
    CHECK(cc_call(vm, "add", &a, &ret, &fret) == 0 && ret == 142);

    CcArgs b = {.ints = {3}, .nints = 1, .flts = {1.5}, .nflts = 1};
    CHECK(cc_call(vm, "scale", &b, &ret, &fret) == 0 && fret == 4.5);

    CcArgs c = {.flts = {5.0}, .f32 = {true}, .nflts = 1};
    CHECK(cc_call(vm, "doubled", &c, &ret, &fret) == 0 && ret == 10);

    long long stack[2] = {9, 10};
    CcArgs    d        = {.ints  = {1, 2, 3, 4, 5, 6, 7, 8},
                          .nints = 8,
                          .stack = stack,
                          .nstack = 2};
    CHECK(cc_call(vm, "ten", &d, &ret, NULL) == 0 && ret == 385);

    CHECK(cc_call(vm, "no_such_function", NULL, &ret, NULL) == -1);
    CHECK(cc_call(vm, "add", &a, &ret, NULL) == 0 && ret == 142);
    cc_free(vm);

    if (failures)
        return 1;
    printf("PASS: cc_call\n");
    return 0;
}
