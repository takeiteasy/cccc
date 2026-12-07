// CCCC_FLAGS: --std=c17 -Wpedantic
// CCCC_EXPECT_STDERR: u8 character literals are a C23 extension
// clang-format off: the literal must start its line.
#if 0
u8'a'
#endif

int main(void) {
    int c =
u8'*';
    return c;
}
