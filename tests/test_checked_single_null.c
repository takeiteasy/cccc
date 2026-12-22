// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

struct pair {
    int x;
};

static int read_x(struct pair *p @single) {
    return p->x;
}

int main(void) {
    return read_x(0);
}
