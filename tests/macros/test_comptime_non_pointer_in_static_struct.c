// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: returns a non-pointer type
// The same message for a struct member of a static local.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] int plain(void) { return 7; }

int main(void) {
    static struct { int a, b; } s = {1, plain()};
    return s.b;
}
