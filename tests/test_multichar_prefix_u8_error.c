// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: multi-character character constant cannot have an encoding prefix
int c = u8'ab';
int main(void) {
    return 42;
}
