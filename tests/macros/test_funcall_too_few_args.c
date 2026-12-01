// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: too few arguments: no argument for parameter 'a'
int one(int a);
[[cccc::comptime]]
Node *probe(void) {
    return MakeFuncCall(MakeVarRef("one"), NULL, 0);
}

int main(void) {
    probe();
    return 0;
}
