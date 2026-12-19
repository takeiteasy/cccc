// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: no case of syntax macro 'set' matches: expected ';'
// CCCC_EXPECT_STDERR: test_syntax_pattern_furthest.c:19: .*set a : b c
// The error is the one of the case that read furthest, pattern or cursor.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("set"))]]
Token *set_cursor(TokCursor *c) {
    TokExpectIdent(c);
    TokExpectPunct(c, "=");
    return NULL;
}

[[cccc::comptime(syntax("set $a:ident : $b:ident ;"))]]
Token *set_colon(Token *a, Token *b) {
    return NULL;
}

int main(void) { set a : b c }
