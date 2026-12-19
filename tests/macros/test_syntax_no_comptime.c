// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -fno-comptime
// CCCC_EXPECT_STDERR: 'swap' is a syntax macro and -fno-comptime is set
// A use needs the comptime pass.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("swap"))]]
Token *swap(TokCursor *c) {
    Token *a = TokExpectIdent(c);
    TokExpectPunct(c, ",");
    Token *b = TokExpectIdent(c);
    TokExpectPunct(c, ";");
    return `${a} ^= ${b}; ${b} ^= ${a}; ${a} ^= ${b};`;
}

int main(void) {
    int a = 1, b = 2;
    swap a, b;
    return 0;
}
