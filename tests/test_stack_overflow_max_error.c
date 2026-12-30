// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -3
// CCCC_EXPECT_STDOUT: Stack space exhausted
// Endless recursion is reported when the stack is full.
static int down(int n) {
    char pad[100000];
    pad[0] = n & 1;
    return down(n ^ 1) + pad[0];
}

int main(void) {
    return down(0) ? 1 : 42;
}
