// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// A computed goto into a sibling block ends the first block's locals.
int main(void) {
    int *p = 0;
    int r  = 0;
    void *target = &&in;
    {
        int x = 7;
        p     = &x;
        goto *target;
    }
    {
        int y  = 1;
        int *q = &y;
    in:
        r = *p + (q ? 0 : 0);
    }
    return r;
}
