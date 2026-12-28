// CCCC_FLAGS: -Wall
// CCCC_EXPECT_STDERR: ignoring return value of function declared with 'nodiscard'

#include <cccc/arguments.h>

[[nodiscard]] int next(int a, int b @default(a + 1)) {
    return b;
}

int main(void) {
    next(1);
    return next(41);
}
