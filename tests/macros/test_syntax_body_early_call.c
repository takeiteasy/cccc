// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'uses_forty' is called before its body is expanded

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

[[cccc::comptime(syntax("call_it"))]]
Token *call_it(TokCursor *c) {
    return uses_forty() == 40 ? `42` : `0`;
}

int main(void) {
    return call_it;
}

static int uses_forty(void) {
    return forty;
}
