// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: nested function 'add' can only be called directly
static int apply(int (*f)(int), int x) {
    return f(x);
}

int main(void) {
    int k = 2;
    int add(int x) {
        return x + k;
    }
    return apply(add, 40);
}
