// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

int main(void) {
    int                 v[4] = {0};
    int *p @array @count(2)  = v;
    return ((char *)p)[8];
}
