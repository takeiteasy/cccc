// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a declaration
__attribute__((comptime)) {}
int main(void) {
    return 42;
}
