// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: bounds are not a valid range
#include <cccc/checked.h>

static int head(int *p @array @count(n), int n) {
    return p[0];
}

int main(void) {
    int v[1] = {0};
    return head(v, -1);
}
