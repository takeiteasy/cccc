// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'p' is already registered
[[cccc::comptime]] Node *p(Obj *fn) {
    return NULL;
}
[[cccc::comptime]] void reg(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(p));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(p));
}
reg();
int main(void) {
    return 0;
}
