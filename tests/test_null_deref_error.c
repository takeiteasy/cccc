// CCCC_NATIVE_SKIP: pointer checks are VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=bounds
// CCCC_EXPECT_STDOUT: NULL POINTER DEREFERENCE

int main(void) {
    volatile int *p = 0;
    return *p;
}
