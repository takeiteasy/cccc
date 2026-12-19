#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] struct S {
    int x;
} f(void);
[[cccc::comptime]] struct S {
    int x;
} f(void) {
    struct S s = {42};
    return s;
}
[[cccc::comptime]] Node *g(void) {
    return MakeIntLiteral(f().x);
}
int main(void) {
    return g();
}
