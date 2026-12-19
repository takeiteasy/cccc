// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: already registered
// CCCC_EXPECT_STDERR: note: 'h' is defined at .*test_member_hook_duplicate_registration\.c:9
#pragma cccc comptime include <cccc/reflection.h>
struct @vhooks V {
    float x;
};

[[cccc::comptime]] Node *h(Node *recv, ...) {
    return MakeIntLiteral(1);
}

[[cccc::comptime(attribute("vhooks"))]] void reg(AttrTarget *target, ...) {
    RegisterMemberHook(AttrTargetType(target), "f", __cccc_reflect(h));
    RegisterMemberHook(AttrTargetType(target), "f", __cccc_reflect(h));
}

int main(void) {
    struct V v = {1};
    return v.f();
    return 0;
}
