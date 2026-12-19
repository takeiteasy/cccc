// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_syntax_output_error\.c:16:
// CCCC_EXPECT_STDERR: error: .*missing
// CCCC_EXPECT_STDERR: in expansion of syntax macro 'call' at .*test_syntax_output_error\.c:16:5 \(defined at .*:9\)
// An error in the output points at the use.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("call"))]]
Token *call(TokCursor *c) {
    return `missing();`;
}

int main(void) {

    int n = 0;
    call
    return n;
}
