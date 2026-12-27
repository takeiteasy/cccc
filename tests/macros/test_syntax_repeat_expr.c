// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '\$x:expr' needs a literal after it

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m { $( $x:expr )* }"))]]
Token *m(TokenSeq *x) {
    return `0`;
}

int main(void) {
    return m { a };
}
