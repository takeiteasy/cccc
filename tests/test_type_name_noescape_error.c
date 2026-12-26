// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\(unnamed\)': @noescape is for parameters
#include <cccc/borrow.h>

int main(void) {
    int x = 42;
    return *(int * @noescape)&x;
}
