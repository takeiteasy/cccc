// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a parameter after one with a @default needs a @default

#include <cccc/arguments.h>

int f(int a @default(1), int b);

int main(void) {
    return 42;
}
