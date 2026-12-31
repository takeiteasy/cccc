// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: constants that do not fit where they are used.

#include <cccc/testing.h>
#pragma cccc suite begin "constant_range"

[[cccc::test(error = "enumerator 'A' needs more than 64 bits")]]
void test_enumerator(void) {
    enum { A = ((__int128)1 << 64) + 5 };
}
[[cccc::test(error = "needs more than 64 bits")]]
void test_negative_enumerator(void) {
    enum { A = -((__int128)1 << 64) };
}
[[cccc::test(error = "enumerator 'B' needs more than 64 bits")]]
void test_counted_enumerator(void) {
    enum { A = 18446744073709551615ull, B };
}
[[cccc::test(error = "needs more than 64 bits")]] void test_wide_enum(void) {
    enum E : __int128 { A = (__int128)1 << 64 };
}
[[cccc::test(error = "does not fit in 'int'")]]
void test_typed_enumerator(void) {
    enum E : int { A = (__int128)1 << 64 };
}
[[cccc::test(error = "does not fit in 'long'")]] void test_large_signed(void) {
    enum E : long { A = 1ull << 63 };
}
[[cccc::test(error = "no integer type holds every enumerator")]]
void test_mixed_enum(void) {
    enum { A = -1, B = 18446744073709551615ull };
}
[[cccc::test(error = "width exceeds its type")]] void test_bitfield(void) {
    struct { int a : ((__int128)1 << 64) + 3; } s;
}
[[cccc::test(error = "width exceeds its type")]] void test_bitfield_long(void) {
    struct { int a : (1LL << 32) + 3; } s;
}
[[cccc::test(error = "index exceeds array bounds")]]
void test_designator(void) {
    int a[3] = {[(1LL << 32) + 1] = 5};
}
[[cccc::test(error = "not a power of two")]] void test_alignas(void) {
    _Alignas(((__int128)1 << 64) + 8) int x;
}
[[cccc::test(error = "not a power of two")]] void test_alignas_negative(void) {
    _Alignas(-(1LL << 40)) int x;
}
[[cccc::test(error = "not a power of two that fits in an int")]]
void test_alignas_large(void) {
    _Alignas(1LL << 32) int x;
}
[[cccc::test(error = "'vector_size' must")]]
void test_vector_size(void) {
    typedef int v __attribute__((vector_size(((__int128)1 << 64) + 16)));
}
[[cccc::test(error = "not a power of two")]]
void test_alignas_24(void) {
    _Alignas(24) int x;
}
[[cccc::test(error = "not a power of two")]] void test_aligned_3(void) {
    int x __attribute__((aligned(3)));
}
[[cccc::test(error = "static assertion failed")]] void test_assert(void) {
    _Static_assert((__int128)0);
}
[[cccc::test]] void test_truth(void) {
    _Static_assert((__int128)1 << 64);
    _Static_assert(0.5);
    AssertEq(__builtin_choose_expr((__int128)1 << 64, 42, 1), 42);
}
[[cccc::test]] void test_allowed(void) {
    _Alignas(0) int x = 1;
    struct { int a : (__int128)3; } s = {3};
    int a[3] = {[(__int128)1] = 5};
    AssertEq(x + s.a + a[1], 9);
}

#pragma cccc suite end
