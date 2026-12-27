// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_syntax_repeat_furthest\.c:12:
// CCCC_EXPECT_STDERR: matches: expected an identifier$

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $v:ident ),* }"))]]
Token *m(TokenSeq *v) {
    return `0`;
}

int main(void) {
    return m { a, 3 };
}
