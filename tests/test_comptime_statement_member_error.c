// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
#pragma cccc comptime include <cccc/reflection.h>
int main(void) {
    struct {
        int b;
    } a = {0};
    @comptime a.b = 1;
    return a.b + 42;
}
