// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be both an attribute handler and a syntax macro
// One role per function.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("f"), attribute("g"))]]
Token *f(TokCursor *c) {
    return NULL;
}

int main(void) {
    return 0;
}
