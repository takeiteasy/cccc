// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'plain' is not a comptime function
#pragma cccc comptime include <cccc/reflection.h>
Node *plain(Obj *fn) {
    return NULL;
}
[[cccc::comptime]] void reg(void) {
    RegisterPass(PASS_FUNCTION, FindGlobal("plain"));
}
reg();
int main(void) {
    return 0;
}
