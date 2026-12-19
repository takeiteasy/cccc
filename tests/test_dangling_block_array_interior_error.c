// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// An interior pointer into a block's array is dangling once the block ends.
int main(int argc, char **argv) {
    int *p;
    {
        int a[8];
        for (int i = 0; i < 8; i++)
            a[i] = i;
        p = &a[argc + 2];
    }
    return *p;
}
