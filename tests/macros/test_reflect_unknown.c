// EXPECT_COMPILE_ERROR
// Test __cccc_reflect(identifier) reflect operator: __cccc_reflect(UnknownName)
// must produce a compile-time error.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad_reflect(void) {
    Type *ty = __cccc_reflect(UnknownName);
    return MakeIntLiteral(0);
}

int main(void) {
    return bad_reflect();
}
