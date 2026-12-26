// CCCC_FLAGS: -Wall -Wno-unused
// EXPECT_RUNTIME_ERROR
// CCCC_EXPECT_STDERR: warning: division by zero \[-Wdiv-by-zero\]
int main(void) {
    if (1 / 0)
        return 1;
    return 42;
}
