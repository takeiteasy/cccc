// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --no-comptime
// CCCC_EXPECT_STDERR: 'one' is a reader and --no-comptime is set

[[cccc::comptime(reader("one"))]]
Token *one(const char *text, Reader *r) {
    return `1`;
}

int main(void) {
    return one``;
}
