// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
#include <cccc/checked.h>

@checked static int past(int *p @array @count(n), int n) {
    @unsafe {
        return p[n];
    }
}

int main(void) {
    int data[3] = {39, 1, 2};
    return past(data, 2);
}
