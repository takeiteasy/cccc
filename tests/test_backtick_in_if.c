// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected an expression
#if `a`
#endif
int main(void) {
    return 42;
}
