// CCCC_FLAGS: --testing
// A \x with no digits is accepted in text the preprocessor drops.
// clang-format off: it does not lex invalid escapes.
#include <cccc/testing.h>
#include <string.h>

#if 0
"\x"
'\x'
'\xZ'
u8"\x"
u"\x"
U"\x"
L'\x'
#elif 0
"\x"
#endif

#define UNUSED "\x"
#define DROP(x) 0
#define STR(x) #x

// Neither names a pragma.
_Pragma("")
_Pragma("\x")

[[cccc::test(return = 42)]]
int test_stringized_and_dropped_arguments(void) {
    if (DROP("\x") != 0)
        return 1;
    if (strcmp(STR("\x"), "\"\\x\"") || strcmp(STR('\x'), "'\\x'"))
        return 2;
    // A backslash before a plain x is not a hex escape.
    return sizeof("\\x") == 3 && sizeof("\x41\\x") == 4 ? 42 : 3;
}
