// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'one' is registered as both a syntax macro and a reader

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("one"))]]
Token *first(TokCursor *c) {
    return `1`;
}

[[cccc::comptime(reader("one"))]]
Token *second(const char *text, Reader *r) {
    return `2`;
}

int main(void) {
    return 0;
}
