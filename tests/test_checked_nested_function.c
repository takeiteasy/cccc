// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

static int v[4];

int main(void) {
    int                 n   = 2;
    int *p @array @count(n) = v;
    int read(void) {
        return p[2];
    }
    return read();
}
