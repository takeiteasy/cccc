// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
x = 1;
#pragma cccc comptime end
int main(void) {
    return 42;
}
