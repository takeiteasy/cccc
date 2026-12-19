// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_syntax_depth\.c:16:
// CCCC_EXPECT_STDERR: syntax macro expansion too deep
// CCCC_EXPECT_STDERR: in expansion of syntax macro 'forever' at .*test_syntax_depth\.c:[0-9]+:[0-9]+ \(defined at .*:10\)
// CCCC_EXPECT_STDERR: note: \.\.\. [0-9]+ more expansion frames
// An expansion that does not end stops at a fixed depth.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forever"))]]
Token *forever(TokCursor *c) {
    return `+ forever`;
}

int main(void) {
    int n = 0;
    return forever;
}
