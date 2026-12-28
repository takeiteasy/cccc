// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @default needs a parameter

#include <cccc/arguments.h>

int a @default(3);

int main(void) {
    return 42;
}
