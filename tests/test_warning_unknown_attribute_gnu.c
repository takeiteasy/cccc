// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -Wno-attributes
// CCCC_EXPECT_STDERR: error: 'bogus' is not supported
// No warning flag turns the refusal off.
int __attribute__((bogus)) x;
int main(void) {
    return 42;
}
