// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: renamed\.c:101:
// CCCC_EXPECT_STDERR: error: undefined variable 'missing'
// CCCC_EXPECT_STDERR: in expansion of syntax macro 'call' at renamed\.c:100:
// An error in a token passed through points where it was written, as `#line`
// renames it.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("call"))]]
Token *call(TokCursor *c) {
    return TokNext(c);
}

int main(void) {
#line 100 "renamed.c"
    return call
           missing;
}
