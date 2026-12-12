// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -V -1
// CCCC_EXPECT_STDERR: -V/--no-vm-heap cannot be combined with -1\.\.-3

int main(void) {
    return 42;
}
