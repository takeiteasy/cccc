// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] {}
int main(void) {
    return 42;
}
