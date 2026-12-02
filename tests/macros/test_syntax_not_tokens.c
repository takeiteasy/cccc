// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'bad' did not return a Token list
// The result is checked.

[[cccc::comptime(syntax("bad"))]]
Token *bad(TokCursor *c) {
    return (Token *)(void *)"text";
}

int main(void) {
    return bad;
}
