#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

static int base = 38;

static int helper(int x) {
    return x + base;
}

static int uses_forty(void) {
    return helper(2) + (forty - 40);
}

[[cccc::comptime(syntax("call_it"))]]
Token *call_it(TokCursor *c) {
    return uses_forty() == 40 ? `42` : `0`;
}

int main(void) {
    return call_it;
}
