// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
// CCCC_NATIVE_SKIP: ends in a trap

#include <cccc/arguments.h>
#include <cccc/checked.h>

int sum(int *@array @count(n) p, int n @default(3)) {
    return p[0] + p[n - 1];
}

int main(void) {
    int a[2] = {40, 2};
    return sum(a);
}
