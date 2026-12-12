// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --safety=uaf,nope
// CCCC_EXPECT_STDERR: unknown --safety detector 'nope'

int main(void) {
    return 42;
}
