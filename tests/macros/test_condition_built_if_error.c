// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected a scalar, not a value of type 'struct Pair'
// A condition whose type is known only once the comptime call expands.
#include <cccc/reflection.h>

struct Pair { int a, b; } pair;
void nothing(void) {}

[[cccc::comptime]] Node *same(Node *n) { return n; }

int main(void) {
    if (same(pair)) {}
    return 42;
}
