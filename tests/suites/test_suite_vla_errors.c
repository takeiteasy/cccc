// CCCC_NATIVE_SKIP: negative tests are VM-only
#include <cccc/testing.h>

#pragma cccc suite begin "vla_errors"

[[cccc::test(error = "a static array must have a constant length")]]
void static_array(void) {
    int n = 3;
    static int a[n];
}

[[cccc::test(error = "a static array must have a constant length")]]
void static_array_with_initializer(void) {
    int n = 3;
    static int a[n][2] = {};
}

[[cccc::test(error = "a static array must have a constant length")]]
void static_thread_local_array(void) {
    int n = 3;
    static _Thread_local int a[n];
}

[[cccc::test(error = "a compound literal array must have a constant length")]]
void compound_literal(void) {
    int n = 3;
    int *p = (int[n]){};
}

[[cccc::test(error = "a compound literal array must have a constant length")]]
void sizeof_compound_literal(void) {
    int           n = 3;
    unsigned long s = sizeof((int[n]){});
}

[[cccc::test(error = "field 'a' must have a constant length")]]
void struct_member(void) {
    int n = 3;
    struct S {
        int a[n];
    } s;
}

[[cccc::test(error = "field 'a' must have a constant length")]]
void union_member(void) {
    int n = 3;
    union {
        int b;
        int a[2][n];
    } u;
}

[[cccc::test]] void pointer_member_and_local_typedef(void) {
    int n = 3;
    typedef int Row[n];
    struct {
        int (*p)[n];
    } s;
    Row a;
    s.p       = &a;
    (*s.p)[1] = 4;
    AssertEq(a[1], 4);
}

[[cccc::test]] void pointer_to_array_may_be_static(void) {
    int n = 3;
    int a[n];
    a[2] = 7;
    static int (*p)[n];
    p = &a;
    AssertEq((*p)[2], 7);
}

[[cccc::test]] void constant_lengths(void) {
    static int a[3] = {1, 2, 3};
    AssertEq(a[2] + ((int[]){4, 5})[1], 8);
}

#pragma cccc suite end
