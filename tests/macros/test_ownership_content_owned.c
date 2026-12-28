// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @owned already implies @content
#include <cccc/ownership.h>

struct A {
    int *v @owned @content;
};

int main(void) { return 0; }
