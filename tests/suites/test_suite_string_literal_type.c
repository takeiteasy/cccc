// CCCC_FLAGS: --testing

// Suite: a string literal is an array of char, not of const char.

#include <cccc/testing.h>
#include <stddef.h>
#pragma cccc suite begin "string_literal_type"

#define IS(type, value) _Generic((value), type: 1, default: 0)

[[cccc::test]] void test_type(void) {
    AssertTrue(IS(char *, "a"));
    AssertTrue(IS(char *, "a" "b"));
    AssertTrue(IS(wchar_t *, L"a"));
    AssertTrue(IS(wchar_t *, "a" L"b"));
    AssertTrue(IS(wchar_t, L'a'));
    AssertTrue(IS(char (*)[2], &"a"));
    AssertTrue(IS(char *, 1 ? "a" : "b"));
    AssertTrue(IS(const char *, (const char *)"a"));
}
[[cccc::test]] void test_auto(void) {
    auto p = "abc";
    AssertTrue(IS(char *, p));
    AssertEq(p[1], 'b');
    typeof("ab") copy = {'x'};
    copy[1]           = 'y';
    AssertEq(copy[1], 'y');
    AssertEq((int)sizeof copy, 3);
}
[[cccc::test]] void test_function_name_is_const(void) {
    AssertTrue(IS(const char *, __func__));
    auto name = __FUNCTION__;
    AssertTrue(IS(const char *, name));
}
[[cccc::test]] void test_literal_in_an_index(void) {
    char a[2] = {0};
    a["b"[0] - 'a'] = 5;
    AssertEq(a[1], 5);
}

#pragma cccc suite end
