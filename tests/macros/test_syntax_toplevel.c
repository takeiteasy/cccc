// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: TokToplevel: only a syntax macro or reader can use it
// TokToplevel belongs to syntax macros.

[[cccc::comptime]]
Node *f(void) {
    TokToplevel(`int x;`);
    return MakeIntLiteral(0);
}

int main(void) {
    return f();
}
