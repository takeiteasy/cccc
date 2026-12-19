// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'uses_forty' is called before its body is expanded

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return uses_forty() == 40 ? `40` : `0`;
}

static int uses_forty(void) {
    return forty;
}

int main(void) {
    return uses_forty() + 2;
}
