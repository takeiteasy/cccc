// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: void value not ignored as it ought to be
// A comptime call that expands to a void call has no value to test.
#include <cccc/reflection.h>

struct Pair { int a, b; } pair;
void nothing(void) {}

[[cccc::comptime]] Node *same(Node *n) { return n; }

int main(void) {
    while (same(nothing())) {}
    return 42;
}
