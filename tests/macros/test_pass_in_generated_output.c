// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: return 42;
// CCCC_REJECT_STDOUT: return 1;
// The pass's rewrite reaches lowered output.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *p(Obj *fn) {
    if (strcmp(ObjName(fn), "answer") != 0)
        return NULL;
    return Quote("{ return 42; }");
}
[[cccc::comptime]] void reg(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(p));
}
reg();
int answer(void) {
    return 1;
}
int main(void) {
    return 7;
}
