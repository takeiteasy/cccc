// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '@' cannot mark a directive
#pragma cccc comptime include <cccc/reflection.h>
@comptime #include <string.h>

int main(void) {
    return 42;
}
