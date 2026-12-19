// CCCC_FLAGS: -Werror=tentative-definition-array
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: array 'a' assumed to have one element

int a[];

int main(void) {
    return 42;
}
