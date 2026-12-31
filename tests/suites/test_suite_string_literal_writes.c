// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: writes to a string literal.

#include <cccc/testing.h>
#pragma cccc suite begin "string_literal_writes"

[[cccc::test(error = "cannot write to a string literal")]] void test_index(void) {
    "abc"[0] = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_deref(void) {
    *"abc" = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_offset(void) {
    *("abc" + 1) = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_reversed_index(void) {
    1["abc"] += 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_increment(void) {
    "abc"[0]++;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_decrement(void) {
    --"abc"[0];
}
[[cccc::test(error = "cannot write to a string literal")]] void test_wide(void) {
    L"abc"[1] = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_cast(void) {
    *(int *)"abc" = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_address(void) {
    *&"abc"[0] = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_array_address(void) {
    (*&"abc")[0] = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_comma(void) {
    (0, "abc")[0] = 1;
}
[[cccc::test(error = "cannot write to a string literal")]] void test_function_name(void) {
    __func__[0] = 1;
}
[[cccc::test]] void test_pointer_in_a_literal_is_followed(void) {
    char  text[]  = "x";
    char *table[] = {text};
    *table[0]     = 'y';
    AssertEq(text[0], 'y');
    if (text[0] == 0)
        **(char **)"12345678" = 1;
}

#pragma cccc suite end
