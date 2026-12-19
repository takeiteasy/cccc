// CCCC_FLAGS: --std=c23
// integer constexpr variable readable from a macro.

#pragma cccc comptime include <cccc/reflection.h>
constexpr int LIMIT = 100;
constexpr int NEG   = -7;

[[cccc::comptime]]
Node *get_limit(void) {
    return ConstexprValue("LIMIT");
}

[[cccc::comptime]]
Node *get_neg(void) {
    return ConstexprValue("NEG");
}

int main(void) {
    if (get_limit() != 100)
        return 1;
    if (get_neg() != -7)
        return 2;
    return 42;
}
