// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

static int bump(_Atomic int *p @array @count(1)) {
    p[1] += 1;
    return 42;
}

int main(void) {
    _Atomic int v[2] = {0};
    return bump(v);
}
