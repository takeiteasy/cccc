// EXPECT_COMPILE_ERROR
// AST vararg access is bounds checked.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad_at(...) {
    return VarargAt(VarargCount());
}

int main(void) {
    return bad_at(1);
}
