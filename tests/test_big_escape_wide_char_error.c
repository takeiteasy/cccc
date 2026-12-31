// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: escape sequence is out of range
int c = L'\x1ffffffff';
int main(void) {
    return 42;
}
