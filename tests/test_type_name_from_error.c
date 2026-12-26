// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\(unnamed\)': @from is for a function's result
#include <cccc/borrow.h>

int main(void) {
    int x = 42;
    return *(int * @from())&x;
}
