// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: function 'g' is initialized like a variable

static int f(int x) {
    return x;
}
int x = 1, g(int) = f;

int main(void) {
    return 42;
}
