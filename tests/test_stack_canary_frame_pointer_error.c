// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -1
// CCCC_EXPECT_STDOUT: Saved frame pointer overwritten
// A write that jumps over the canary to the saved frame pointer.
static void put(int *p, int i) { p[i] = 7; }

static void smash(int i) {
    int a[4] = {0};
    put(a, i);
}

int main(void) {
    smash(8);
    return 42;
}
