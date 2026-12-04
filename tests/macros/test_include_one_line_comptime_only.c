// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incomplete type

#pragma cccc comptime include <locale.h>
struct lconv value;
int main(void) { return 42; }
