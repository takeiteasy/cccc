// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: this value is not an Obj \*
// A number is not a handle.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *f(void) {
    Obj *o = NULL;
    o      = 5;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
