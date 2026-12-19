// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 1 \('n'\) of comptime function 'inner' is not 'Node \*'
// MacroExpand runs a call the way its expansion would, with the same check.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *inner(int n) {
    return MakeIntLiteral(n);
}

[[cccc::comptime]]
Node *outer(Node *call) {
    return MacroExpand(call);
}

int main(void) {
    return outer(inner(42));
}
