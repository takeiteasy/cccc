// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Consolidated suite: a function declarator takes no initializer.

#include <cccc/testing.h>
#pragma cccc suite begin "fn_initializer_errors"

static int successor(int x) {
    return x + 1;
}

typedef int Unary(int);

[[cccc::test(error = "function 'p' is initialized like a variable")]]
void test_function_typedef_initialized(void) {
    Unary p = successor;
}

[[cccc::test(error = "function 'q' is initialized like a variable")]]
void test_typeof_function_initialized(void) {
    __typeof__(successor) q = successor;
}

[[cccc::test(error = "function 'g' is initialized like a variable")]]
void test_function_declarator_initialized(void) {
    int g(int) = successor;
}

[[cccc::test(error = "function 'g' is initialized like a variable")]]
void test_function_after_object_initialized(void) {
    int x = 1, g(int) = successor;
}

[[cccc::test(error = "function 'q' is initialized like a variable")]]
void test_function_in_for_init(void) {
    for (__typeof__(successor) q = successor;;)
        break;
}

#pragma cccc suite end
