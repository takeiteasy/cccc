// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -fno-comptime
// CCCC_EXPECT_STDERR: 'one' is a reader and -fno-comptime is set

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("one"))]]
Token *one(const char *text, Reader *r) {
    return `1`;
}

int main(void) {
    return one``;
}
