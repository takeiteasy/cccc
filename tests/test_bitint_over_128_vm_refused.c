// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: _BitInt\(256\) is not supported in the VM
// CCCC_EXPECT_STDERR: build natively
// The VM runs _BitInt up to 128 bits; -c=native lowers wider ones.
int main(void) {
    _BitInt(256) x = 5wb;
    return (int)(x * x);
}
