// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible pointer types
void take(const int *p) { (void)p; }

int main(void) {
    void (*fp)(const int *) = take;
    void (*gp)(int *)       = fp;
    (void)gp;
    return 42;
}
