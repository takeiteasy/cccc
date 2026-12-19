// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: variable name omitted
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
{}
#pragma cccc comptime end
int main(void) {
    return 42;
}
