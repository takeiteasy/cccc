// CCCC_FLAGS: --testing

// Suite: the largest escapes a character type holds.

#include <cccc/testing.h>
#pragma cccc suite begin "escape_range"

[[cccc::test]] void test_limits(void) {
    AssertEq("\x000041"[0], 'A');
    AssertEq("\377"[0], -1);
    AssertEq(u"\xffff"[0], 0xffff);
    AssertTrue(U"\xffffffff"[0] == 0xffffffff);
    AssertTrue(L'\xffffffff' == (typeof(L'a'))-1);
}
[[cccc::test]] void test_joined_with_wide(void) {
    AssertEq(("\x1ff" L"")[0], 0x1ff);
    AssertEq(("a" "\x1ff" u"")[1], 0x1ff);
}
#if 0
"\x1ff"
#endif
#define STRING(x) #x
[[cccc::test]] void test_not_a_literal(void) {
    AssertEq((int)sizeof(STRING("\x1ff")), 8);
}

#pragma cccc suite end
