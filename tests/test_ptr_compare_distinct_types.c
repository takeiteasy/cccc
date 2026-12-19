// CCCC_EXPECT_STDERR: comparison of distinct pointer types.*\[-Wcompare-distinct-pointer-types\]
int main(void) {
    int   a = 0;
    long  b = 0;
    int  *x = &a;
    long *y = &b;
    (void)(x == y);
    (void)(x < y);
    return 42;
}
