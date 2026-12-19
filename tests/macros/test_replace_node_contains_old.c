// ReplaceNode rejects a new node that holds the old one.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: would contain its parent

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *wrap_pass(Obj *fn) {
    Node *v = StripImplicit(NodeLhs(BlockAt(FnBody(fn), 0)));
    ReplaceNode(v, MakeBinary(NK_ADD, v, MakeIntLiteral(1)));
    return NULL;
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(wrap_pass));
}
install();

int f(void) {
    return 1;
}

int main(void) {
    return 42;
}
