// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: :5: int ext\(int\);
// CCCC_EXPECT_STDERR: undefined function in macro bytecode: 'ext'
#pragma cccc comptime include <cccc/reflection.h>
int ext(int);

[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

static int uses_forty(void) {
    return ext(forty);
}

[[cccc::comptime(syntax("call_it"))]]
Token *call_it(TokCursor *c) {
    return uses_forty() == 40 ? `42` : `0`;
}

int main(void) {
    return call_it;
}
