// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: this value is not a Token \*
// A number is not a token list.

[[cccc::comptime]]
Node *f(void) {
    Token *t = `${5}`;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
