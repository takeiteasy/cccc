// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: TokSeqAddSeq: the list holds Token \* entries

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("m $( $x:int ),* ;"))]]
Token *m(TokenSeq *x) {
    TokSeqAddSeq(x, TokSeqNew());
    return `0;`;
}

int main(void) {
    return m 1, 2;
}
