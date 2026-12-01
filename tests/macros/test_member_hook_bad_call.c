// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: too many arguments
struct __attribute__((vhooks)) V {
    float x;
};

int one(int a);

[[cccc::comptime]] Node *h(Node *recv, ...) {
    Node *args[2] = {MakeIntLiteral(1), MakeIntLiteral(2)};
    return MakeFuncCall(MakeVarRef("one"), args, 2);
}

[[cccc::comptime(attribute("vhooks"))]] void reg(AttrTarget *target, ...) {
    __builtin_register_member_hook(AttrTargetType(target), "f",
                                   __cccc_reflect(h));
}

int main(void) {
    struct V v = {1};
    return v.f();
    return 0;
}
