// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: expected '\('

[[cccc::comptime]]
Node *bad(void) {
    TokExpectList(TokOpen(Tokenize("{}")));
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
