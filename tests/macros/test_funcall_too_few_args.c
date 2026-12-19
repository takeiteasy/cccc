// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: too few arguments: no argument for parameter 'a'
#pragma cccc comptime include <cccc/reflection.h>
int one(int a);
[[cccc::comptime]]
Node *probe(void) {
    return MakeFuncCall(MakeVarRef("one"), NULL, 0);
}

int main(void) {
    probe();
    return 0;
}
