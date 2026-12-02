// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader 'one' is defined twice, first at .*test_reader_twice\.c:6

// A reader name has one function.
[[cccc::comptime(reader("one"))]]
Token *first(const char *text, Reader *r) {
    return `1`;
}

[[cccc::comptime(reader("one"))]]
Token *second(const char *text, Reader *r) {
    return `2`;
}

int main(void) {
    return 0;
}
