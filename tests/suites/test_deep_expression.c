// CCCC_FLAGS: --testing

// An operator chain of thousands of terms compiles and runs, in the VM and
// through the serializer.

#include <cccc/testing.h>
#define T10(x) x + x + x + x + x + x + x + x + x + x
#define T100(x)                                                                \
    T10(x) + T10(x) + T10(x) + T10(x) + T10(x) + T10(x) + T10(x) + T10(x) +    \
        T10(x) + T10(x)
#define T1000(x)                                                               \
    T100(x) + T100(x) + T100(x) + T100(x) + T100(x) + T100(x) + T100(x) +      \
        T100(x) + T100(x) + T100(x)

#define K10(x) x + 1 + 2 + 3 + 4 + 5 + 6 + 7 + 8 + 9
#define K100(x)                                                                \
    K10(x) + 1 + K10(1) + K10(1) + K10(1) + K10(1) + K10(1) + K10(1) +         \
        K10(1) + K10(1) + K10(1)

static int identity(int x) {
    return x;
}

static int sum3000(int x) {
    return T1000(x) + T1000(x) + T1000(x);
}

[[cccc::test]]
void test_long_addition_chain(void) {
    AssertEq(sum3000(1), 3000);
    AssertEq(sum3000(7), 21000);
}

[[cccc::test]]
void test_long_constant_tail_chain(void) {
    AssertEq(K10(0), 45);
    AssertEq(K100(0), 45 + 1 + 9 * 46);
}

[[cccc::test]]
void test_long_chain_with_a_call_at_the_bottom(void) {
    AssertEq(identity(1) + T1000(1) + T1000(1) + T1000(1), 3001);
}
