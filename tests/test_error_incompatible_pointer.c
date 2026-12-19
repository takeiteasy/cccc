// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: incompatible pointer types
int main(void) {
    int   x = 0;
    long *p = &x;
    return p != 0;
}
