// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: undefined variable 'q'

#include <cccc/arguments.h>

int f(int (*cb)(int q), int b @default(q));

int main(void) {
    return f(0);
}
