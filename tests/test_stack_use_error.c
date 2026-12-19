// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=stack,stack-errors
// CCCC_EXPECT_STDOUT: STACK OVERFLOW: Stack usage exceeded 75% threshold
// Runaway recursion is reported once the stack passes 75% of its size.
static int down(int n) {
    int pad[64];
    pad[0] = n;
    return n == 0 ? pad[0] : down(n - 1) + pad[0];
}

int main(void) {
    return down(1000000) ? 1 : 42;
}
