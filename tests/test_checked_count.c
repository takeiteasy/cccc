// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

static int past_end(int *p @array @count(n), int n) {
    return p[n];
}

int main(void) {
    int v[4] = {0};
    return past_end(v, 3);
}
