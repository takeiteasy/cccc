// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

static int before(int *p @array @count(n), int n) {
    return p[-1];
}

int main(void) {
    int v[4] = {0};
    return before(v + 1, 3);
}
