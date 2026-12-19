// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: :13: +static int \(\*p\)\(int\) = ext;
// CCCC_EXPECT_STDERR: unsupported macro relocation to undefined function: ext
#pragma cccc comptime include <cccc/reflection.h>
int ext(int);

[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

static int uses_forty(void) {
    static int (*p)(int) = ext;
    return p ? forty : 0;
}

[[cccc::comptime(syntax("call_it"))]]
Token *call_it(TokCursor *c) {
    return uses_forty() == 40 ? `42` : `0`;
}

int main(void) {
    return call_it;
}
