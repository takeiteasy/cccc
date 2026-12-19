// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// A later, smaller array tagged over part of a dead array's extent trims the
// dead range instead of replacing it: the elements outside the new array still
// answer as dangling.
static void leak(int **out) {
    int arr[16];
    for (int i = 0; i < 16; i++) {
        arr[i] = i;
        out[i] = (int *)((char *)arr + i * sizeof(int)); // interior, untagged
    }
}

static int reuse(int **in) {
    int pad[64]; // re-covers the dead array's memory with a live frame
    int small[4];
    int *keep = &small[0];
    pad[0]    = 0;
    small[0]  = 0;
    int sum   = 0;
    for (int i = 1; i < 16; i++) // arr[0] is the exact-tagged base
        sum += *in[i];
    return sum + *keep;
}

int main(void) {
    int *ps[16];
    leak(ps);
    return reuse(ps) ? 1 : 42;
}
