#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

static int uses_forty(void) {
    return forty;
}

[[cccc::comptime(syntax("call_it"))]]
Token *call_it(TokCursor *c) {
    return uses_forty() == 40 ? `42` : `0`;
}

int main(void) {
    return call_it;
}
