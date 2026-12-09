// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '#pragma GCC visibility pop' with no matching push
#pragma GCC visibility pop
int main(void) {
    return 42;
}
