// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: non-floating-point argument in call to '__builtin_iseqsig'

int main(void) {
    return __builtin_iseqsig(1, 2);
}
