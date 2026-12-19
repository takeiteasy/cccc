// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: expected ','

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad(void) {
    TokExpectPunct(TokOpen(Tokenize("a b")), ",");
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
