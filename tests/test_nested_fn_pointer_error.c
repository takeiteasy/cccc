// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: nested function 'same' can only be called directly
int main(void) {
    int same(int x) {
        return x;
    }
    int (*p)(int) = &same;
    return p(42);
}
