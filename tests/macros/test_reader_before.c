// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader 'late' is not defined
// A reader applies from its registration on.

int early = late`x`;

[[cccc::comptime(reader("late"))]]
Token *late(const char *text, Reader *r) {
    return `1`;
}

int main(void) {
    return 0;
}
