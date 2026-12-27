// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: has no entries for a '\$\(\.\.\.\)\+'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $a:ident ($( $v:ident ),*) ($( $w:ident ),*)"))]]
Token *m(Token *a, TokenSeq *v, TokenSeq *w) {
    return `$( ${TokSeqNew()} )+`;
}

int main(void) {
    m q (a, b, c) (d, e)
}
