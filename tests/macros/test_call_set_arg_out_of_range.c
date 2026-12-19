// CallSetArg names an argument the call does not have.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: argument index out of range

#pragma cccc comptime include <cccc/reflection.h>
int twice(int x) {
    return x * 2;
}

[[cccc::comptime]] Node *arg_pass(Obj *fn) {
    if (strcmp(ObjName(fn), "f") == 0)
        CallSetArg(StripImplicit(NodeLhs(BlockAt(FnBody(fn), 0))), 3,
                   MakeIntLiteral(1));
    return NULL;
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(arg_pass));
}
install();

int f(void) {
    return twice(1);
}

int main(void) {
    return 42;
}
