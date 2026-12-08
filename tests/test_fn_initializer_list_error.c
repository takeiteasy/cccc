// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: function 'q' is initialized like a variable

static int f(int x) {
    return x;
}
typedef int F(int);
F p, q = f;

int main(void) {
    return 42;
}
