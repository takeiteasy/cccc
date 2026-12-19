// CCCC_FLAGS: --std=c17
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] struct {
    char c[sizeof(int)];
    int x;
} f(void) {
    __typeof__(f()) s = {{0}, 42};
    return s;
}
[[cccc::comptime]] Node *g(void) {
    return MakeIntLiteral(f().x);
}
int main(void) {
    return g();
}
