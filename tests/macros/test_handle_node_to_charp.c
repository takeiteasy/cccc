// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot convert a Node \* to 'char\*'
// A handle is not a string.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    char *s = MakeIntLiteral(42);
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
