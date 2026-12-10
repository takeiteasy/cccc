// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible pointer types
int main(void) {
    long  l[2] = {0};
    int  *p    = l;
    (void)p;
    return 42;
}
