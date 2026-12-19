// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible pointer types
int main(void) {
    char        *s  = 0;
    char       **pp = &s;
    const char **cp = pp;
    (void)cp;
    return 42;
}
