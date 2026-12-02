// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: 'bogus' is not supported
// A known name earlier in the list does not hide an unknown one.
void f(void) __attribute__((cold, bogus));

int main(void) {
    return 42;
}
