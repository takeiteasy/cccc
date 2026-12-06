// CCCC_FLAGS: --testing

// An operator chain of thousands of terms compiles and runs, in the VM and
// through the serializer.

#define T10(x) x + x + x + x + x + x + x + x + x + x
#define T100(x)                                                                \
    T10(x) + T10(x) + T10(x) + T10(x) + T10(x) + T10(x) + T10(x) + T10(x) +    \
        T10(x) + T10(x)
#define T1000(x)                                                               \
    T100(x) + T100(x) + T100(x) + T100(x) + T100(x) + T100(x) + T100(x) +      \
        T100(x) + T100(x) + T100(x)

static int sum3000(int x) {
    return T1000(x) + T1000(x) + T1000(x);
}

[[cccc::test]]
void test_long_addition_chain(void) {
    AssertEq(sum3000(1), 3000);
    AssertEq(sum3000(7), 21000);
}
