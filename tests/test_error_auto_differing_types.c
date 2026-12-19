// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'auto' infers a different type here
int main(void) {
    auto a = 1, b = 2.0;
    return a + (int)b;
}
