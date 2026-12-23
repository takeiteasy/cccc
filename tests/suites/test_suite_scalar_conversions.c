// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative tests
// Pairs of scalar types with no conversion between them are errors.

#include <cccc/testing.h>

#pragma cccc suite begin "scalar_conversions"

[[cccc::test(error = "initializing type")]]
void test_double_initializes_pointer(void) {
    int *p = 1.5;
}

[[cccc::test(error = "assigning to type")]]
void test_double_assigned_to_pointer(void) {
    int *p;
    p = 1.5;
}

static void takes(int *p) {}

[[cccc::test(error = "incompatible type for argument 1")]]
void test_double_passed_as_pointer(void) {
    takes(1.5);
}

[[cccc::test(error = "returning type")]]
int *test_double_returned_as_pointer(void) {
    return 1.5;
}

[[cccc::test(error = "initializing type")]]
void test_pointer_initializes_double(void) {
    int    x;
    double d = &x;
}

[[cccc::test(error = "initializing type")]]
void test_nullptr_initializes_int(void) {
    int n = nullptr;
}

[[cccc::test(error = "invalid cast")]]
void test_double_cast_to_pointer(void) {
    (void)(int *)1.5;
}

[[cccc::test(error = "invalid cast")]]
void test_pointer_cast_to_double(void) {
    int x;
    (void)(double)&x;
}

[[cccc::test(error = "initializing type")]]
void test_double_initializes_member(void) {
    struct {
        int *p;
    } s = {1.5};
}

#pragma cccc suite end
