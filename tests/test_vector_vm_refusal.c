// EXPECT_COMPILE_ERROR
// CCCC_NATIVE_SKIP: the refusal is the VM's
// CCCC_EXPECT_STDERR: vector arithmetic is not supported in the VM; build natively
typedef int i4 __attribute__((vector_size(16)));

int main(void) {
    i4 a = {1, 2, 3, 4};
    a += a;
    return a[0];
}
