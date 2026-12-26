// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\(unnamed\)': bounds need
#include <cccc/checked.h>

int main(void) {
    int x = 42;
    return *(int * @count(1))&x;
}
