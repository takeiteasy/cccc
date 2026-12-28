// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @default takes one value

#include <cccc/arguments.h>

int f(int a @default(1, 2));

int main(void) {
    return f();
}
