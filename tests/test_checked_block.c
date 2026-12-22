// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

static int v[4];

static int get(int *p @array @count(n), int n) {
    int (^read)(void) = ^{ return p[2]; };
    return read();
}

int main(void) {
    return get(v, 2);
}
