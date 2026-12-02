// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: token quote: directives are not allowed
// A directive line in a quote.

[[cccc::comptime]]
Node *f(void) {
    Token *t = ```
        a
        #define B
    ```;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
