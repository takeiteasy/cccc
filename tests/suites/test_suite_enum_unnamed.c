// CCCC_FLAGS: --testing

// Suite: an unnamed enum with an underlying type inside a function.

#include <cccc/testing.h>
#pragma cccc suite begin "enum_unnamed"

typedef int name;

[[cccc::test]] void test_block_scope(void) {
    enum : unsigned char { BYTE = 200 } b = BYTE;
    AssertTrue(sizeof b == 1 && b == 200);
}
[[cccc::test]] void test_after_label(void) {
    switch (1) {
        case 1:
            enum : short { SHORT = 7 } s = SHORT;
            AssertTrue(sizeof s == 2 && s == 7);
    }
}
[[cccc::test]] void test_typedef_name_is_label(void) {
    int n = 0;
    goto name;
    n = 9;
name:
    AssertEq(n, 0);
}

#pragma cccc suite end
