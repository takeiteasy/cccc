// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -1
// CCCC_EXPECT_STDOUT: Return address overwritten
// A write that jumps over the canary to the return address.
static void put(int *p, int i) { p[i] = 7; }

static void smash(int i) {
    int a[4] = {0};
    put(a, i);
}

int main(void) {
    smash(10);
    return 42;
}
