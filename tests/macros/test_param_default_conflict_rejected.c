// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: conflicts with an earlier declaration of 'f'

#include <cccc/arguments.h>

int f(int a @default(1));
int f(int a @default(2));

int main(void) {
    return f();
}
