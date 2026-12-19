// An error in a comptime function body is not blamed on a macro expansion.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: undefined variable 'nope'
// CCCC_REJECT_STDERR: expanded from macro

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *f(void) {
    int x = nope;
    return MakeIntLiteral(x);
}

int main(void) { return f(); }
