// CCCC_FLAGS: -Wmultichar
// CCCC_EXPECT_STDERR: multi-character character constant
int c = 'ÿÿ';
int main(void) {
    return 42;
}
