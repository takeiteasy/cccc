// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: incompatible type for argument 1
#pragma cccc comptime include <cccc/reflection.h>
struct A {
    int x;
};
struct B {
    double y;
};
int takes_b(struct B b);
[[cccc::comptime]]
Node *probe(Node *a) {
    Node *args[1] = {a};
    return MakeFuncCall(MakeVarRef("takes_b"), args, 1);
}

int main(void) {
    struct A a = {1};
    probe(a);
    return 0;
}
