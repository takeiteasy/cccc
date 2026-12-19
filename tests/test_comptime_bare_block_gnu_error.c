// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
__attribute__((comptime)) {}
int main(void) {
    return 42;
}
