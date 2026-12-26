// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: this pointer and the atomic object's point to different types
int main(void) {
    int    a = 1;
    double b = 2;
    __atomic_store(&a, &b, __ATOMIC_SEQ_CST);
    return 42;
}
