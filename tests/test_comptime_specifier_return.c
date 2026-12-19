#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] typeof(int) a(void);
[[cccc::comptime]] typeof(int) a(void) {
    return 1;
}
[[cccc::comptime]] __typeof__(a()) b(void) {
    return 2;
}
[[cccc::comptime]] _Atomic(int) c(void) {
    return 3;
}
[[cccc::comptime]] _BitInt(8) d(void) {
    return 4;
}
[[cccc::comptime]] int (*pick(void))(void) {
    return a;
}
[[cccc::comptime]] typeof(int) v = 29;
[[cccc::comptime]] _Atomic(int) *unused(void);
[[cccc::comptime]] _Atomic(int) *unused(void) {
    return nullptr;
}

#pragma cccc comptime begin
typeof(int) e(void) {
    return 1;
}
typeof(int) w = 1;
#pragma cccc comptime end

[[cccc::comptime]] Node *sum(void) {
    return MakeIntLiteral(a() + b() + c() + d() + pick()() + e() +
                          GetComptimeInt("v") + GetComptimeInt("w"));
}
int main(void) {
    return sum();
}
