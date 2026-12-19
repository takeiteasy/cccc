// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: static declaration of 'g' follows non-static declaration

int g(void);
static int g(void) {
    return 0;
}

int main(void) {
    return 42;
}
