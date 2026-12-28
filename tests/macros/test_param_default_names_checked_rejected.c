// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a @default cannot name 'p', whose own mark names a parameter

#include <cccc/arguments.h>
#include <cccc/checked.h>

int f(int *@array @count(n) p, int n, int k @default(p[0]));

int main(void) {
    return 42;
}
