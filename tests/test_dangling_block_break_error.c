// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// Leaving a block with break, or continue on the last iteration, still ends
// its locals.
int main(void) {
    int *p = 0;
    for (int i = 0; i < 3; i++) {
        int x = i;
        p     = &x;
        if (i == 1)
            break;
    }
    return *p;
}
