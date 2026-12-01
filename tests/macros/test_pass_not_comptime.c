// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'plain' is not a comptime function
Node *plain(Obj *fn) {
    return NULL;
}
[[cccc::comptime]] void reg(void) {
    __builtin_register_pass(PASS_FUNCTION, FindGlobal("plain"));
}
reg();
int main(void) {
    return 0;
}
