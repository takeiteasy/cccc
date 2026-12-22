// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: dynamic_check condition cannot have side effects
#include <cccc/checked.h>

int main(void) {
    int n = 0;
    dynamic_check(++n == 1);
    return 42;
}
