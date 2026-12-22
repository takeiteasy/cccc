// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a bounds expression cannot have side effects
#include <cccc/checked.h>

static int head(int *p @array @count(i++), int i) {
    return *p;
}

int main(void) {
    return 42;
}
