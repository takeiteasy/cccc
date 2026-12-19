// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDOUT: ^#pragma demo define g$
// CCCC_EXPECT_STDOUT: ^#pragma cccc reader raw$
// CCCC_REJECT_STDOUT: comptime

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("demo", "define"))]]
Token *define_global(TokCursor *args) {
    return NULL;
}

[[cccc::comptime(reader("raw"))]]
Token *raw(const char *text, Reader *r) {
    return NULL;
}

#pragma demo define g
#pragma cccc reader raw
as written
#pragma cccc end
int main(void) { return 42; }
