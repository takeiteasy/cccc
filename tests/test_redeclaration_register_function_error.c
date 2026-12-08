// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid storage class for function 'g'

register int g(void);

int main(void) {
    return 42;
}
