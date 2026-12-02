// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a Node \* is not a Token \*
// Splices are Token lists only.

[[cccc::comptime]]
Node *f(void) {
    Token *t = `${MakeIntLiteral(1)}`;
    return MakeIntLiteral(42);
}

int main(void) {
    return f();
}
