// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: TokSeqSeqAt: the entries are Token \*, use TokSeqAt

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $( $x:int ),* ;"))]]
Token *m(TokenSeq *x) {
    TokSeqSeqAt(x, 0);
    return `0;`;
}

int main(void) {
    return m 1, 2;
}
