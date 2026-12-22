// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

int main(void) {
    int                             v[4] = {1, 2, 3, 4};
    int *p @array @bounds(v, v + 2)      = v;
    int                             sum  = 0;
    for (int i = 0; i < 3; i++)
        sum += *p++;
    return sum;
}
