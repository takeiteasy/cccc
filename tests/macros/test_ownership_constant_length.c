// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: the length in @content has to be a member of the same struct
#include <cccc/ownership.h>

struct A {
    int *v @content(3);
};

int main(void) { return 0; }
