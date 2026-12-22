// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: no known bounds; use assume_
#include <cccc/checked.h>

static int take(int *raw) { return dynamic_count(raw, 4)[0]; }

int main(void) {
    int v[4] = {42};
    return take(v);
}
