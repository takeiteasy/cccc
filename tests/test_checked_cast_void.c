// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: void pointer has no element size
#include <cccc/checked.h>

int main(void) {
    int   v[4] = {42};
    void *p    = v;
    return assume_count(p, 4) != 0;
}
