// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible pointer types
static void take(const char **p) { (void)p; }

int main(void) {
    char *a[2] = {0};
    take(a);
    return 42;
}
