// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: too few arguments

#include <cccc/arguments.h>

int f(int a @default(1));
int (*fp)(int) = f;

int main(void) {
    return fp();
}
