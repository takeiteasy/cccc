// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'bad' must be declared 'Token \*bad_fn\(TokCursor \*\)'
// A cursor macro takes a cursor and returns tokens.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("bad"))]]
Token *bad_fn(int c) {
    return `0`;
}

int main(void) {
    return bad;
}
