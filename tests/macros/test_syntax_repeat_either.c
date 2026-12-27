// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: matches: expected '=', ',' or '\}'$

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $v:ident $( = $x:int )? ),* }"))]]
Token *m(TokenSeq *v, TokenSeq *x) {
    return `0`;
}

int main(void) {
    return m { a 5 };
}
