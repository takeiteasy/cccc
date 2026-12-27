// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\$\(\.\.\.\)\*' needs a '\$\{\.\.\.\}' in it

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $a:ident ($( $v:ident ),*) ($( $w:ident ),*)"))]]
Token *m(Token *a, TokenSeq *v, TokenSeq *w) {
    return `$( x )*`;
}

int main(void) {
    m q (a, b, c) (d, e)
}
