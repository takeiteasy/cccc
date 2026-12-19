// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: too many arguments
#pragma cccc comptime include <cccc/reflection.h>
int one(int a);
[[cccc::comptime]]
Node *probe(void) {
    Node *args[2] = {MakeIntLiteral(1), MakeIntLiteral(2)};
    return MakeFuncCall(MakeVarRef("one"), args, 2);
}

int main(void) {
    probe();
    return 0;
}
