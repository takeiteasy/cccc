// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be used in expression position
//
// A comptime function that returns a statement (Quote() wraps several of them
// in a block) is used where an expression is needed.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *gen(void) {
    return Quote("int i; i = 3; return i;");
}

int test(void) {
    int r = gen();
    return r;
}

int main(void) {
    return test();
}
