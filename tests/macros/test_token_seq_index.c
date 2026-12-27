// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: TokSeqAt: index 2 is outside a list of 2

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $( $x:int ),* ;"))]]
Token *m(TokenSeq *x) {
    TokSeqAt(x, 2);
    return `0;`;
}

int main(void) {
    return m 1, 2;
}
