// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pointer type mismatch in conditional expression
int main(int c, char **v) {
    (void)v;
    int   a = 0;
    long  b = 0;
    void *r = c ? (int *)&a : (long *)&b;
    return r != 0;
}
