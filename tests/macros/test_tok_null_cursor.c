// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: TokCursor is NULL

[[cccc::comptime]]
Node *bad(void) {
    TokNext(NULL);
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
