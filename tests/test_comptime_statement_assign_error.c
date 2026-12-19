// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
int main(void) {
    int x = 0;
    [[cccc::comptime]] x = 1;
    return x + 42;
}
