// CCCC_NATIVE_SKIP: provenance tracking is VM-only
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=provenance,arith
// CCCC_EXPECT_STDOUT: INVALID POINTER ARITHMETIC
// CCCC_EXPECT_STDOUT: Origin:      STACK
// CCCC_EXPECT_STDOUT: Object size: 16 bytes

int main(void) {
    int  a[4] = {1, 2, 3, 4};
    int *p    = (int *)&a; // `&a` records the 16-byte object
    int *q    = p + 4;     // one past the end is fine
    (void)q;
    p = p + 5;             // past it
    return 42;
}
