// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
int main(void) {
    struct {
        int b;
    } a = {0};
    @comptime a.b = 1;
    return a.b + 42;
}
