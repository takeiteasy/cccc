// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: custom message

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad(void) {
    TokError(TokOpen(Tokenize("oops")), "custom message");
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
