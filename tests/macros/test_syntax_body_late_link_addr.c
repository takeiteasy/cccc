#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

static int uses_forty(void) {
    return forty;
}

[[cccc::comptime(syntax("via_pointer"))]]
Token *via_pointer(TokCursor *c) {
    static int (*const table[])(void) = {uses_forty};
    int (*direct)(void)               = uses_forty;
    return direct() + table[0]() == 80 ? `42` : `0`;
}

int main(void) {
    return via_pointer;
}
