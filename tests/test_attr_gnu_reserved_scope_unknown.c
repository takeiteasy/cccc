// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: 'bogus' is not supported
// The reserved `__gnu__::` scope; the message names the attribute.
[[__gnu__::bogus]] void f(void);

int main(void) {
    return 42;
}
