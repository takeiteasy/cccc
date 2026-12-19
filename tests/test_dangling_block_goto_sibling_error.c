// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// A goto from one block into a sibling block ends the first block's locals.
int main(void) {
    int *p = 0;
    int r  = 0;
    {
        int x = 7;
        p     = &x;
        goto in;
    }
    {
        int y = 1;
        int *q = &y;
    in:
        r = *p + (q ? 0 : 0);
    }
    return r;
}
