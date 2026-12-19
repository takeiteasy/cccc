// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
int main(void) {
    [[cccc::comptime]] {
        int x;
    }
    return 42;
}
