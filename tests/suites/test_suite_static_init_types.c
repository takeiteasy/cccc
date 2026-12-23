// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative tests
// Static-storage initializers are type checked as block ones are, and an
// integer converted to a pointer, or back, is an error.

#include <cccc/testing.h>

int        si_x;
static int (^si_make(int k))(char) {
    return nullptr;
}
void       si_g(int n) { si_x = n; }

#pragma cccc suite begin "static_init_types"

[[cccc::test(error = "incompatible pointer types")]]
void test_static_function_pointer(void) {
    static void (*f)(char *) = si_g;
}

[[cccc::test(error = "incompatible pointer types")]]
void test_block_return_signature(void) {
    static int (^(*f)(int))(int) = si_make;
}

[[cccc::test(error = "incompatible pointer to integer conversion")]]
void test_array_to_integer(void) {
    int  a[2];
    long n = a;
}

[[cccc::test(error = "incompatible pointer to integer conversion")]]
int test_array_returned_as_integer(void) {
    static int a[2];
    return a;
}

[[cccc::test(error = "incompatible pointer types")]]
void test_static_pointee(void) {
    static char *p = (char *)0 == 0 ? &si_x : &si_x;
}

[[cccc::test(error = "incompatible pointer types")]]
void test_static_member(void) {
    static struct {
        char *a;
    } s = {&si_x};
}

[[cccc::test(error = "incompatible pointer types")]]
void test_static_compound_literal(void) {
    static char **p = (char *[]){&si_x};
}

[[cccc::test(error = "incompatible integer to pointer conversion")]]
void test_static_integer_to_pointer(void) {
    static int *p = 5;
}

[[cccc::test(error = "incompatible pointer to integer conversion")]]
void test_static_pointer_to_integer(void) {
    static long n = &si_x;
}

[[cccc::test(error = "incompatible integer to pointer conversion")]]
void test_integer_to_pointer(void) {
    int *p;
    p = 5;
}

#pragma cccc suite end
