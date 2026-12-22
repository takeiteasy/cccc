// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pointer arithmetic on a \[\[cccc::single\]\] pointer
#include <cccc/checked.h>

static int next(int *p @single) {
    return *(p + 1);
}

int main(void) {
    return 42;
}
