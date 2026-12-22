// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

struct buffer {
    int *data @array @count(len);
    int len;
};

int main(void) {
    int v[4]          = {0};
    struct buffer buf = {v, 2};
    buf.data[2] += 1;
    return 42;
}
