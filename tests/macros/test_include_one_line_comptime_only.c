// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incomplete type

#pragma cccc comptime include <locale.h>
int main(void) {
    struct lconv value;
    return 42;
}
