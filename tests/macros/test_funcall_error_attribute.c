// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: do not call
#pragma cccc comptime include <cccc/reflection.h>
[[gnu::error("do not call")]] int forbidden(void);
[[cccc::comptime]]
Node *probe(void) {
    return MakeFuncCall(MakeVarRef("forbidden"), NULL, 0);
}

int main(void) {
    probe();
    return 0;
}
