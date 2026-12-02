// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: unclosed '\('

[[cccc::comptime]]
Node *bad(void) {
    TokExpectPunct(TokOpen(Tokenize("(a")), "(");
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
