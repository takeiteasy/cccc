// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: no case of syntax macro 'swap' matches: expected an identifier
// CCCC_EXPECT_STDERR: case of syntax macro 'swap' defined at .*test_syntax_no_match\.c
// The name is keyword-like from its registration on.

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
    int swap = 3;
    return swap;
}
