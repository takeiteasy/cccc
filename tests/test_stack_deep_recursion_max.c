// CCCC_NATIVE_SKIP: the depth is chosen for the VM's stack
// CCCC_FLAGS: -3
// Recursion past the size the stack starts with is not an error.
static int down(int n) {
    char pad[1000];
    pad[0] = 1;
    return n ? down(n - 1) + pad[0] : 0;
}

int main(void) {
    return down(1800) == 1800 ? 42 : 1;
}
