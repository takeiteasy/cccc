// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -3
// CCCC_EXPECT_STDERR: UNINITIALIZED VARIABLE READ
// Positive control for the address-taken exemption: a genuinely uninitialised
// local whose address is never taken must still be caught, or an over-broad
// addr_taken/is_captured/is_block_var guard could silently disable the whole
// detector. Fails if the CHKI guard is made unconditional.
int main(void) {
    int x;
    int y = 10;
    int z = x + y;
    return z;
}
