// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a @default cannot leave out its own argument

#include <cccc/arguments.h>

int f(int a @default(f()));

int main(void) {
    return f();
}
