// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'mode' is not supported

typedef int si_t __attribute__((mode(SI)));

int main(void) {
    return 42;
}
