// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass: unknown kind 7
[[cccc::comptime]] Node *p(Obj *fn) {
    return NULL;
}
[[cccc::comptime]] void reg(void) {
    RegisterPass(7, __cccc_reflect(p));
}
reg();
int main(void) {
    return 0;
}
