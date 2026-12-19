// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pass 'p' is already registered
// CCCC_EXPECT_STDERR: note: 'p' is defined at .*test_pass_duplicate_registration\.c:5
#pragma cccc comptime include <cccc/reflection.h>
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
