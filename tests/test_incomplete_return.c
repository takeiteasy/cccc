// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: incomplete return type in function definition
struct N;
struct N f(void) {
    for (;;)
        ;
}
int main(void) {
    return 42;
}
