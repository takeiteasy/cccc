// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\$\{n\}' is not a Token \* or a TokenSeq \*

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $a:ident ($( $v:ident ),*) ($( $w:ident ),*)"))]]
Token *m(Token *a, TokenSeq *v, TokenSeq *w) {
    Node *n = MakeIntLiteral(1);
    return `$( ${n} ${v} )*`;
}

int main(void) {
    m q (a, b, c) (d, e)
}
