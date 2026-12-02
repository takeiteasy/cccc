// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pattern syntax macros are not supported yet
// Patterns are not read yet.

[[cccc::comptime(syntax("f $x"))]]
Token *f(TokCursor *c) {
    return NULL;
}

int main(void) {
    return 0;
}
