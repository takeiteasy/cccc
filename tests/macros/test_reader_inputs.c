// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: tests/macros/reader_other_input.c
// CCCC_EXPECT_STDERR: reader 'here' is not defined
// A reader is not visible in another command-line input.

int from_other_input(void);

int main(void) {
    return here``;
}
