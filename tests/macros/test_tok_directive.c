// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: Tokenize: directives are not allowed

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *bad(void) {
    Tokenize("a\n#define X");
    return MakeIntLiteral(0);
}

int main(void) {
    return bad();
}
