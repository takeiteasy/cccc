// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Suite: arguments __attribute__((malloc(...))) refuses.

#include <cccc/testing.h>

static int not_a_function;

[[cccc::test(error = "malloc argument 'missing' is not a function")]]
void test_undeclared(void) {
    extern void *f(int) __attribute__((malloc(missing, 1)));
}

[[cccc::test(error = "malloc argument 'not_a_function' is not a function")]]
void test_variable(void) {
    extern void *f(int) __attribute__((malloc(not_a_function, 1)));
}

[[cccc::test(error = "expected function name in malloc attribute")]]
void test_no_name(void) {
    extern void *f(int) __attribute__((malloc(1)));
}
