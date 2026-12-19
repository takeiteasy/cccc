// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: not a function
#pragma cccc comptime include <cccc/reflection.h>
struct @vhooks V {
    int f;
};

[[cccc::comptime]] Node *h(Node *recv, ...) {
    return MakeIntLiteral(1);
}

[[cccc::comptime(attribute("vhooks"))]] void reg(AttrTarget *target, ...) {
    RegisterMemberHook(AttrTargetType(target), "f", __cccc_reflect(h));
}

int main(void) {
    struct V v = {1};
    return v.f();
    return 0;
}
