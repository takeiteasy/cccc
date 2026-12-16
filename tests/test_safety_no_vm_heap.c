// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -fno-vm-heap -1
// CCCC_EXPECT_STDERR: -fno-vm-heap cannot be combined with -1\.\.-3

int main(void) {
    return 42;
}
