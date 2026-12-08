// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: redefinition of parameter 'a'

int g(int a, int a);

int main(void) {
    return 42;
}
