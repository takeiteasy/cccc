// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: escape sequence is out of range
int n = sizeof(u8"\x100");
int main(void) {
    return 42;
}
