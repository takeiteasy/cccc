// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: already registered
struct __attribute__((vhooks)) V {
    float x;
};

[[cccc::comptime]] Node *h(Node *recv, ...) {
    return MakeIntLiteral(1);
}

[[cccc::comptime(attribute("vhooks"))]] void reg(AttrTarget *target, ...) {
    __builtin_register_member_hook(AttrTargetType(target), "f",
                                   __cccc_reflect(h));
    __builtin_register_member_hook(AttrTargetType(target), "f",
                                   __cccc_reflect(h));
}

int main(void) {
    struct V v = {1};
    return v.f();
    return 0;
}
