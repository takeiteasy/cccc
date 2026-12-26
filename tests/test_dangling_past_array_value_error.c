// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// Marking a live array as in use covers only the array: a pointer to an ended
// function's local beside it is still reported.
static int *leak(void) {
    int  a[16];
    int *p = a;
    p[0]   = 1;
    return p;
}

static int use(int *dead) {
    int  live[4] = {1, 2, 3, 4};
    int  one     = 1;
    int *p       = one ? live : live + 1;
    return p[1] + *dead;
}

int main(void) { return use(leak()) ? 42 : 1; }
