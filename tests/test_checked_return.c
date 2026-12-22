// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

static int * @array @count(2) first_two(int *p) {
    return p;
}

int main(void) {
    int v[4] = {0};
    return first_two(v)[2];
}
