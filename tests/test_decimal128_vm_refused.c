// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: _Decimal128 is not supported in the VM
// CCCC_EXPECT_STDERR: build natively
// The VM does not run decimal values; -c=native and -m lower them.
int main(void) {
    _Decimal128 d = 1.5dl;
    return (int)d;
}
