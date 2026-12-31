// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: array lengths that are refused.

#include <cccc/testing.h>
#pragma cccc suite begin "array_lengths"

[[cccc::test(error = "array length -1 is negative")]] void test_static(void) {
    static int a[4 - 5];
}
[[cccc::test(error = "array length -1 is negative")]]
void test_automatic(void) {
    int a[4 - 5];
}
[[cccc::test(error = "array length -1 is negative")]] void test_extern(void) {
    extern int a[-1];
}
[[cccc::test(error = "array length -1 is negative")]] void test_typedef(void) {
    typedef int T[-1];
}
[[cccc::test(error = "array length -1 is negative")]] void test_member(void) {
    struct { int a[-1]; } s;
}
[[cccc::test(error = "array length -1 is negative")]]
void test_parameter(void) {
    int f(int a[-1]);
}
[[cccc::test(error = "array length -1 is negative")]] void test_size(void) {
    int n = sizeof(int[-1]);
}
[[cccc::test(error = "array length -1 is negative")]] void test_inner(void) {
    static int a[2][-1];
}
[[cccc::test(error = "array is larger than 2 GiB")]] void test_too_long(void) {
    extern char a[4294967297LL];
}
[[cccc::test(error = "array is larger than 2 GiB")]] void test_too_large(void) {
    extern int a[0x20000000];
}
[[cccc::test(error = "array is larger than 2 GiB")]] void test_unsigned(void) {
    extern char a[-1ull];
}
[[cccc::test(error = "array is larger than 2 GiB")]] void test_wide(void) {
    static char a[((__int128)1 << 64) + 4];
}
[[cccc::test]] void test_limits(void) {
    static int none[0];
    AssertEq((long)sizeof(char[0x7fffffff]), 0x7fffffff);
    AssertEq((int)sizeof none, 0);
}

#pragma cccc suite end
