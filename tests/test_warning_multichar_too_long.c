// CCCC_FLAGS: -Wmultichar
// CCCC_EXPECT_STDERR: character constant too long for its type.*\[-Wmultichar\]
int c = 'abcde';
int main(void) {
    return 42;
}
