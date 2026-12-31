// CCCC_FLAGS: --testing

// Suite: a u8 string literal is made of unsigned char.

#include <cccc/testing.h>
#include <string.h>
#pragma cccc suite begin "u8_literals"

#define IS_UTF8(x) _Generic((x)[0], unsigned char: 1, default: 0)

static char          plain[]  = u8"\u00e9", joined[] = "a" u8"\u00e9";
static unsigned char bytes[]  = u8"\u00e9";
static const char   *pointer  = u8"text";
constexpr unsigned char fixed[] = "a" u8"\u00e9";

[[cccc::test]] void test_type(void) {
    AssertTrue(IS_UTF8(u8"a"));
    AssertTrue(IS_UTF8("a" u8"b"));
    AssertTrue(IS_UTF8(u8"a" "b"));
    AssertTrue(!IS_UTF8("a"));
    AssertEq((int)sizeof(u8"\u00e9"), 3);
}
#define PLAIN "b"
[[cccc::test]] void test_macro_keeps_its_type(void) {
    AssertTrue(IS_UTF8(u8"a" PLAIN));
    AssertTrue(!IS_UTF8(PLAIN));
}
[[cccc::test]] void test_values(void) {
    AssertEq(u8"\u00e9"[0], 0xc3);
    AssertEq((u8"a" "\xff")[1], 255);
    AssertEq("\xff"[0], -1);
}
[[cccc::test]] void test_arrays(void) {
    AssertEq(plain[0], (char)0xc3);
    AssertEq(joined[1], (char)0xc3);
    AssertEq(bytes[0], 0xc3);
    AssertEq(fixed[1], 0xc3);
    AssertEq(strcmp(pointer, "text"), 0);
}

#pragma cccc suite end
