// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// Leaving a block with a computed goto ends its locals.
int main(void) {
    int *p = 0;
    void *target = &&out;
    {
        int x = 7;
        p     = &x;
        goto *target;
    }
out:
    return *p;
}
