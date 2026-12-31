// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: a constexpr object holds its exact initializer.

#include <cccc/testing.h>
#pragma cccc suite begin "constexpr_values"

[[cccc::test(error = "cannot be represented exactly")]]
void test_unsigned_char(void) {
    constexpr unsigned char c = 300;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_bool(void) {
    constexpr bool b = 3;
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_negative(void) {
    constexpr unsigned u = -1;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_static(void) {
    static constexpr signed char c = 128;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_long(void) {
    constexpr long long l = 18446744073709551615ull;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_bitint(void) {
    constexpr _BitInt(5) b = 16;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_wide(void) {
    constexpr long l = (__int128)1 << 70;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_widest(void) {
    constexpr unsigned _BitInt(200) u = -1;
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_wide_negative(void) {
    constexpr unsigned __int128 u = -1;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_array(void) {
    constexpr unsigned char a[] = {1, 300};
}
[[cccc::test(error = "cannot be represented exactly")]] void test_string(void) {
    constexpr unsigned char s[] = "\xff";
}
[[cccc::test(error = "cannot be represented exactly")]] void test_member(void) {
    constexpr struct { unsigned char c; } s = {300};
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_bitfield(void) {
    constexpr struct { unsigned b : 3; } s = {9};
}
[[cccc::test(error = "cannot be represented exactly")]] void test_union(void) {
    constexpr union { unsigned char c; int i; } u = {300};
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_literal(void) {
    int n = (constexpr unsigned char){300};
}
[[cccc::test(error = "add an 'f' suffix or cast it")]] void test_float(void) {
    constexpr float f = 0.1;
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_overflow(void) {
    constexpr float f = 1e300;
}
[[cccc::test(error = "cannot be represented exactly")]] void test_half(void) {
    constexpr _Float16 f = 70000;
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_float_from_int(void) {
    constexpr float f = 16777217;
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_double_from_int(void) {
    constexpr double d = 9007199254740993;
}
[[cccc::test(error = "cannot be represented exactly")]]
void test_complex(void) {
    constexpr float _Complex z = 0.1;
}
[[cccc::test(error = "is not an integer")]] void test_int_from_double(void) {
    constexpr int i = 3.0;
}
[[cccc::test(error = "is not an integer")]] void test_bool_from_double(void) {
    constexpr bool b = 1.0;
}
[[cccc::test(error = "constexpr pointer initializer is not null")]]
void test_pointer(void) {
    constexpr int *p = (int *)1;
}
[[cccc::test]] void test_integers(void) {
    constexpr unsigned char c = (unsigned char)300;
    constexpr __int128 w = -1;
    constexpr unsigned long long u = 18446744073709551615ull;
    constexpr char s[] = "\xff";
    constexpr unsigned char u8[] = u8"\xff";
    constexpr typeof(*L"") wide[] = L"\u20ac";
    constexpr typeof(*u"") u16[] = u"\xffff";
    constexpr typeof(*U"") u32[] = U"\xffffffff";
    AssertTrue(u8[0] == 255 && wide[0] == 0x20ac && u16[0] == 0xffff &&
               u32[0] == 0xffffffff);
    AssertEq(c, 44);
    AssertTrue(w < 0 && u > 0 && s[0] == '\xff');
}
[[cccc::test]] void test_reals(void) {
    constexpr float  f = 0.1f, g = (float)0.1, h = f * 3.0f, n = -0.0;
    constexpr double d = f, i = 9007199254740992;
    constexpr float  nan = __builtin_nan(""), inf = __builtin_inf();
    AssertTrue(f == g && d == f && i > 0 && h > d && n == 0);
    AssertTrue(nan != nan && inf > 1);
}
[[cccc::test]] void test_others(void) {
    struct s { int a; float f; };
    constexpr struct s a = {1, 0.5}, b = a;
    constexpr int *p = nullptr;
    AssertTrue(b.f == 0.5f && !p);
}

#pragma cccc suite end
