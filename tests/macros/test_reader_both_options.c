// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be both a syntax macro and a reader

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("one"), reader("one"))]]
Token *one(TokCursor *c) {
    return `1`;
}

int main(void) {
    return 0;
}
