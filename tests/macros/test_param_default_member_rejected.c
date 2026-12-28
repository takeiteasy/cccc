// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @default on a struct member is not supported yet

#include <cccc/arguments.h>

struct S {
    int a @default(3);
};

int main(void) {
    return 42;
}
