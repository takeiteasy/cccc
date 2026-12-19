// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'bad' did not return a Token list
// The result is checked.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("bad"))]]
Token *bad(TokCursor *c) {
    return (Token *)(void *)"text";
}

int main(void) {
    return bad;
}
