// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Suite: where a custom attribute is rejected.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime(attribute("len"))]] void len_attr(AttrTarget *target,
                                                   Node       *n) {
}

[[cccc::test(error = "custom attribute 'len' is not valid here")]]
void test_cast(void) {
    int *p = (int * @len(3))0;
    (void)p;
}

[[cccc::test(error = "custom attribute 'len' is not valid here")]]
void test_type_name(void) {
    (void)sizeof(int * @len(3));
}

[[cccc::test(error = "custom attribute 'len' is not valid on a statement")]]
void test_block(void) {
    @len(1) {}
}

[[cccc::test(error = "undefined variable 'missing'")]]
void test_unknown_name(void) {
    int *p @len(missing) = 0;
    (void)p;
}

[[cccc::test(error = "return attribute 'len' conflicts")]]
void test_return_conflict(void) {
    extern int * @len(3) f(void);
    extern int * @len(4) f(void);
}

[[cccc::test(error = "object attribute 'len' conflicts")]]
void test_object_conflict(void) {
    extern int * @len(3) p;
    extern int * @len(4) p;
}
