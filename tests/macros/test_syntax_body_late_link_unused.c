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
    int never = 0;
    if (never)
        return uses_forty() == 40 ? `0` : `1`;
    return `42`;
}

int main(void) {
    return call_it;
}
