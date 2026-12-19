// EXPECT_COMPILE_ERROR
// using $@N as an expression operand (outside a statement
// list) must produce a compile-time error.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad_splice(Node *x) {
    // $@1 is a list splice — it cannot be used as an expression operand.
    return __builtin_quote("$@1 + 1", x);
}

int main(void) {
    int v = 0;
    int r = bad_splice(v);
    return r;
}
