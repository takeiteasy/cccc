// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// A pointer to a block's local is dangling once the block ends.
int main(void) {
    int *p;
    {
        int x = 41;
        p     = &x;
    }
    return *p + 1;
}
