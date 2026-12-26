// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: atomic operation on an unsupported type
typedef int V4 __attribute__((vector_size(16)));

int main(void) {
    V4 a = {1}, b = {2}, c;
    __atomic_exchange(&a, &b, &c, __ATOMIC_SEQ_CST);
    return 42;
}
