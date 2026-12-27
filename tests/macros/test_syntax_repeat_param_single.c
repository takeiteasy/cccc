// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 'v' must be a 'Token \*'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $v:ident )? }"))]]
Token *m(TokenSeq *v) {
    return `0`;
}

int main(void) {
    return m { a };
}
