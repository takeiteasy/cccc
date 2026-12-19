// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: _Decimal32 is not supported in the VM
// CCCC_EXPECT_STDERR: build natively
// The VM does not run decimal values; -c=native and -m lower them.
int main(void) {
    _Decimal32 d = 1.5df;
    return (int)d;
}
