// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_syntax_builder\.c:15:
// CCCC_EXPECT_STDERR: syntax macro 'make' built 'made' with the AST builders
// A syntax macro cannot declare through the AST builders yet.

[[cccc::comptime(syntax("make"))]]
Token *make(TokCursor *c) {
    Node *fn = MakeFunction("made", GetType("int"));
    FnSetBody(fn, Quote("return 42;"));
    return NULL;
}

int made(void);

make

int main(void) {
    return made();
}
