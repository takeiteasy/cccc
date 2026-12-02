// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: directives are not allowed
// The output cannot hold directives.

[[cccc::comptime(syntax("bad"))]]
Token *bad(TokCursor *c) {
    return ```
#define X 1
```;
}

int main(void) {
    return bad;
}
