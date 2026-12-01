// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'p' is already registered
[[cccc::comptime]] Node *p(Obj *fn) {
    return NULL;
}
[[cccc::comptime]] void reg(void) {
    __builtin_register_pass(PASS_FUNCTION, __cccc_reflect(p));
    __builtin_register_pass(PASS_FUNCTION, __cccc_reflect(p));
}
reg();
int main(void) {
    return 0;
}
