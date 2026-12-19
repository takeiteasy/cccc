// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '#pragma GCC pop_options' with no matching push_options
#pragma GCC pop_options
int main(void) {
    return 42;
}
