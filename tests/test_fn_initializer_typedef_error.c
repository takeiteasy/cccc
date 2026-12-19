// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: function 'p' is initialized like a variable

static int f(int x) {
    return x;
}
typedef int F(int);
F p = f;

int main(void) {
    return 42;
}
