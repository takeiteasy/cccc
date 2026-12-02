// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_syntax_output_error\.c:15:
// CCCC_EXPECT_STDERR: error: .*missing
// CCCC_EXPECT_STDERR: in expansion of syntax macro 'call' at .*test_syntax_output_error\.c:15:5 \(defined at .*:8\)
// An error in the output points at the use.

[[cccc::comptime(syntax("call"))]]
Token *call(TokCursor *c) {
    return `missing();`;
}

int main(void) {

    int n = 0;
    call
    return n;
}
