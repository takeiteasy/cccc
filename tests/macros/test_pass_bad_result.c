// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'p' returned an expression for 'main', not a statement or block
[[cccc::comptime]] Node *p(Obj *fn) {
    return MakeIntLiteral(1);
}
[[cccc::comptime]] void reg(void) {
    __builtin_register_pass(PASS_FUNCTION, __cccc_reflect(p));
}
reg();
int main(void) {
    return 0;
}
