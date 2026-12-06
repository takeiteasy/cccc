// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pointer type mismatch in conditional expression

int main(void) {
    int   x  = 42;
    int  *ip = &x;
    long *lp = 0;
    return *(int *)(1 ? ip : lp);
}
