// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: expected an identifier
// CCCC_EXPECT_STDERR: in reader 'name'
// A failed TokExpect* in a reader is not a non-match.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("name"))]]
Token *name(const char *text, Reader *r) {
    TokCursor *c = TokOpen(Tokenize(text));
    return TokExpectIdent(c);
}

int main(void) {
    return name`1`;
}
