// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader expansion too deep

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("again"))]]
Token *again(const char *text, Reader *r) {
    return Tokenize("again``");
}

int main(void) {
    return again``;
}
