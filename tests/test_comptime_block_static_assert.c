#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
static_assert(sizeof(int) == 4, "int");
_Static_assert(sizeof(int[2]) == 2 * sizeof(int), "array");
int f(void) {
    return 42;
}
#pragma cccc comptime end

[[cccc::comptime]] Node *g(void) {
    return MakeIntLiteral(f());
}
int main(void) {
    return g();
}
