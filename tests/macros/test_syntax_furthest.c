// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_syntax_furthest\.c:26:
// CCCC_EXPECT_STDERR: no case of syntax macro 'two' matches: expected ';'
// CCCC_EXPECT_STDERR: case of syntax macro 'two' defined at .*:10:
// CCCC_EXPECT_STDERR: case of syntax macro 'two' defined at .*:16:
// The failure of the case that got furthest is the one reported.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("two"))]]
Token *shallow(TokCursor *c) {
    TokExpectPunct(c, "+");
    return NULL;
}

[[cccc::comptime(syntax("two"))]]
Token *deep(TokCursor *c) {
    TokExpectIdent(c);
    TokExpectIdent(c);
    TokExpectPunct(c, ";");
    return NULL;
}

int main(void) {
    two a
        b
        c;
}
