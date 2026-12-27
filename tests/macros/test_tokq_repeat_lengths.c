// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\$\{v\}' has 3 entries and '\$\{w\}' has 2 in one '\$\(\.\.\.\)\*'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $a:ident ($( $v:ident ),*) ($( $w:ident ),*)"))]]
Token *m(Token *a, TokenSeq *v, TokenSeq *w) {
    return `$( ${v} ${w} )*`;
}

int main(void) {
    m q (a, b, c) (d, e)
}
