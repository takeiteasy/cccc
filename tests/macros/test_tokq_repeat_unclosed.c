// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unclosed '..' in token quote

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $a:ident ($( $v:ident ),*) ($( $w:ident ),*)"))]]
Token *m(Token *a, TokenSeq *v, TokenSeq *w) {
    return `$( ${v}`;
}

int main(void) {
    m q (a, b, c) (d, e)
}
