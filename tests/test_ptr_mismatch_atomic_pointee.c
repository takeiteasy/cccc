// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible pointer types
int main(void) {
    _Atomic int  a  = 0;
    _Atomic int *pa = &a;
    int         *p  = pa;
    (void)p;
    return 42;
}
