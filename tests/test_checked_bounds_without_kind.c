// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: bounds need
#include <cccc/checked.h>

static int head(int *p @count(3)) {
    return *p;
}

int main(void) {
    return 42;
}
