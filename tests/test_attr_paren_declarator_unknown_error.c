// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: 'bogus' is not supported
// After a parenthesised declarator.
int (*fp)(void) __attribute__((bogus));

int main(void) {
    return 42;
}
