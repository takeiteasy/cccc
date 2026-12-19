// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
int main(void) {
    int x = 0;
    [[cccc::comptime]] if (x)
        return 1;
    return 42;
}
