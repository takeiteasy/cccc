// multiple comptime variables of different types, declared in any
// order relative to macros that use them.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
int base = 20;

[[cccc::comptime]]
Node *doubled(void) {
    return MakeIntLiteral(GetComptimeInt("base") * 2);
}

[[cccc::comptime]]
int bonus = 2;

[[cccc::comptime]]
Node *total(void) {
    int64_t b = GetComptimeInt("base");
    int64_t n = GetComptimeInt("bonus");
    return MakeIntLiteral(b + n);
}

int main(void) {
    if (doubled() != 40)
        return 1;
    if (total() != 22)
        return 2;
    return 42;
}
