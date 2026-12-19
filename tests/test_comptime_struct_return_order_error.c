// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: call to undeclared function 'f'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *g(void) {
    return MakeIntLiteral(f().x);
}
[[cccc::comptime]] struct S {
    int x;
} f(void) {
    struct S s = {42};
    return s;
}
int main(void) {
    return g();
}
