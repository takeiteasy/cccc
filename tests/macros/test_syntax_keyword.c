// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'while' is a keyword and cannot be a syntax macro
// A keyword cannot be a trigger.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("while"))]]
Token *f(TokCursor *c) {
    return NULL;
}

int main(void) {
    return 0;
}
