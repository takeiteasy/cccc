// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a cast to a pointer type in a checked region
#include <cccc/checked.h>

@checked
static int f(int *p @single) {
    return *(int * @single)p;
}

int main(void) {
    int x = 42;
    return f(&x);
}
