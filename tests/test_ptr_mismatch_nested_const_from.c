// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible pointer types
int main(void) {
    const char  *s  = 0;
    const char **cp = &s;
    char       **pp = cp;
    (void)pp;
    return 42;
}
