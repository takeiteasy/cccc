// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: enumerators that their underlying type cannot hold.

#include <cccc/testing.h>
#pragma cccc suite begin "enum_range"

[[cccc::test(error = "enumerator 'A' does not fit in 'unsigned char'")]]
void test_written(void) {
    enum E : unsigned char { A = 300 };
}
[[cccc::test(error = "enumerator 'B' does not fit in 'unsigned char'")]]
void test_counted(void) {
    enum E : unsigned char { A = 255, B };
}
[[cccc::test(error = "does not fit in")]] void test_counted_signed(void) {
    enum E : long long { A = 9223372036854775807LL, B };
}
[[cccc::test(error = "does not fit in")]] void test_counted_unsigned(void) {
    enum E : unsigned long long { A = 18446744073709551615ull, B };
}
[[cccc::test(error = "does not fit in")]] void test_negative(void) {
    enum E : unsigned long long { A = -1 };
}
[[cccc::test(error = "does not fit in")]] void test_unsigned(void) {
    enum E : long long { A = 9223372036854775808ull };
}
[[cccc::test(error = "value of enumerator 'C' does not fit in 'bool'")]]
void test_bool(void) {
    enum E : bool { A, B, C };
}
[[cccc::test(error = "bit-field width exceeds its type")]]
void test_bool_bits(void) {
    enum E : bool { A };
    struct { enum E e : 2; } s;
}
[[cccc::test]] void test_limits(void) {
    enum E : signed char { LOW = -128, HIGH = 127 };
    enum F : unsigned long long { NEAR = 18446744073709551614ull, LAST };
    enum G : int { BELOW = -1, ZERO, ONE };
    AssertEq((int)LOW, -128);
    AssertEq((int)ZERO, 0);
    AssertTrue(LAST == 18446744073709551615ull);
}

#pragma cccc suite end
