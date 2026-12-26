// CCCC_FLAGS: -o /dev/null
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: nested function 'get' can only be called directly
int main(void) {
    int get(void) {
        return 42;
    }
    static int (*p)(void) = get;
    return p();
}
