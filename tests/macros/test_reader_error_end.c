// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_reader_error_end\.c:13: .*more
// CCCC_EXPECT_STDERR: error: expected more
// An offset past the text is the closing backtick.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("more"))]]
Token *more_reader(const char *text, Reader *r) {
    ReaderError(r, 1000, "expected more");
    return NULL;
}

int main(void) { more`more`; return 0; }
