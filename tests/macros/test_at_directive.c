// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '@' cannot mark a directive
@comptime #include <string.h>

int main(void) {
    return 42;
}
