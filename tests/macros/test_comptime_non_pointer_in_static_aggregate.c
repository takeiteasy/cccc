// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: returns a non-pointer type
// A comptime function that returns a value cannot sit in a static array
// initializer; the message is the expression-position one.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] int plain(void) { return 7; }

static int a[2] = {plain(), 1};

int main(void) { return a[0]; }
