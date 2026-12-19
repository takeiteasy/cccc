// CCCC_FLAGS: --testing
// Stray bytes are accepted in text the preprocessor drops.
// clang-format off: it does not lex them.
#include <string.h>

#if 0
'ÿ'
u"ÿ"
U"ÿ"
L"ÿ"
u8"ÿ"
aÿb
  Â 
#endif

#define UNUSED  U"ÿ"
#define DROP(x) 0
#define STR(x) #x

[[cccc::test(return = 42)]]
int test_dropped_arguments(void) {
    return DROP() + DROP(U"ÿ") + DROP('ÿ') + DROP(u8"ÿ") + 42;
}

[[cccc::test(return = 42)]]
int test_stringized(void) {
    if (strcmp(STR(), "\001"))
        return 1;
    return sizeof(STR(U"ÿ")) == 5 ? 42 : 2;
}
