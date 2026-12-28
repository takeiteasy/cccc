// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @default needs a value

#include <cccc/arguments.h>

int f(int a @default);

int main(void) {
    return 42;
}
