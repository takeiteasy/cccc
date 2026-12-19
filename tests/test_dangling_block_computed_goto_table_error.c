// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// A label address taken in a static table reaches a sibling block.
int main(void) {
    static void *table[] = {&&in};
    int *p = 0;
    int r  = 0;
    {
        int x = 7;
        p     = &x;
        goto *table[0];
    }
    {
        int y  = 1;
        int *q = &y;
    in:
        r = *p + (q ? 0 : 0);
    }
    return r;
}
