// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: write the length without quotes, @owned\(n\)
#include <cccc/ownership.h>

struct A {
    int *v @owned("n");
    int  n;
};

int main(void) { return 0; }
