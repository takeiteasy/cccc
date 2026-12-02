// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader\(\.\.\.\) expects one name

[[cccc::comptime(reader("two words"))]]
Token *two(const char *text, Reader *r) {
    return NULL;
}

int main(void) {
    return 0;
}
