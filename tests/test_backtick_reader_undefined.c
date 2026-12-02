// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader 'fmt' is not defined
int fmt`a`;
int main(void) {
    return 42;
}
