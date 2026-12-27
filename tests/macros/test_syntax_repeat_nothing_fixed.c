// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a '\$\(\.\.\.\)' needs something in it that is always there

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $( $v:ident )? )* }"))]]
Token *m(TokenSeq *v) {
    return `0`;
}

int main(void) {
    return m { a };
}
