// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: TokenSeq

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $( $x:int ),* ;"))]]
Token *m(TokenSeq *x) {
    TokText(x);
    return `0;`;
}

int main(void) {
    return m 1, 2;
}
