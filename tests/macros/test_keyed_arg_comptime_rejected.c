// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: keyed arguments do not apply to a comptime function

#include <cccc/arguments.h>
#include <cccc/reflection.h>

[[cccc::comptime]] Node *pick(Node *a, Node *b) {
    return a;
}

int main(void) {
    return pick(.a = 42, .b = 1);
}
