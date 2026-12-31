// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: escape sequence is out of range
int n = sizeof("\777");
int main(void) {
    return 42;
}
