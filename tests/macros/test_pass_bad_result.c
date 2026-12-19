// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'p' returned an expression for 'main', not a statement or block
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *p(Obj *fn) {
    return MakeIntLiteral(1);
}
[[cccc::comptime]] void reg(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(p));
}
reg();
int main(void) {
    return 0;
}
