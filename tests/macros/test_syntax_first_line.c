// CCCC_FLAGS: --testing
// A registration on the first line does not reach the headers injected ahead of
// the file, which use `count` as a name.
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("count"))]]
Token *count_one(TokCursor *c) {
    return `1`;
}

[[cccc::test]]
void one(void) {
    int n = count;
    AssertEq(n, 1);
}
