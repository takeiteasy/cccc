// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
static void f(int x) {
    (void)x;
}
int main(void) {
    __attribute__((comptime)) f(1);
    return 42;
}
