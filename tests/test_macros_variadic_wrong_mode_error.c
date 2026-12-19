// EXPECT_COMPILE_ERROR
// string vararg access is only valid for global-generation macros.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad_mode(...) {
    return MakeStringLiteral(VarargStrAt(0));
}

int main(void) {
    return bad_mode(1) ? 42 : 1;
}
