// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot be passed through '...'
#pragma cccc comptime include <cccc/reflection.h>
int sum(int n, ...);
[[cccc::comptime]]
Node *probe(Node *h) {
    Node *args[2] = {MakeIntLiteral(1), h};
    return MakeFuncCall(MakeVarRef("sum"), args, 2);
}

int main(void) {
    _Float16 h = 1;
    probe(h);
    return 0;
}
