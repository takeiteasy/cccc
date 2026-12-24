// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: analysis pass 'change' changed the body of 'main'

#include <cccc/reflection.h>

[[cccc::comptime]] void change(Obj *fn) {
    ReplaceNode(FnBody(fn), Quote("{ return 1; }"));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_ANALYSIS, __cccc_reflect(change));
}
install();

int main(void) { return 42; }
