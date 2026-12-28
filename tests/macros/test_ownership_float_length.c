// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: the length 'n' is not an integer
#include <cccc/ownership.h>

struct A {
    int   *v @owned(n);
    double n;
};

int main(void) { return 0; }
