// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// Leaving a block with goto ends its locals.
int main(void) {
    int *p = 0;
    {
        int x = 7;
        p     = &x;
        goto out;
    }
out:
    return *p;
}
