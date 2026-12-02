// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: expected an identifier

[[cccc::comptime]]
Node *bad(void) {
    TokExpectIdent(TokOpen(Tokenize("1")));
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
