// CCCC_FLAGS: --testing
// A member hook builds the call for `v.f(args)` on a type with no member f; the
// result is typed in the surrounding expression.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
struct @vhooks V {
    float x, y;
};

float v_sum(float x, float y) {
    return x + y;
}

float v_add(float x, float y, float d) {
    return x + y + d;
}

[[cccc::comptime]] Node *sum_hook(Node *recv, ...) {
    Node *args[2] = {MakeMember(recv, "x"), MakeMember(CopyNode(recv), "y")};
    return MakeFuncCall(MakeVarRef("v_sum"), args, 2);
}

// The call's arguments arrive parsed and unconverted: `40` is an int here and
// the checker converts it to the float parameter.
[[cccc::comptime]] Node *add_hook(Node *recv, ...) {
    Node *args[3] = {MakeMember(recv, "x"), MakeMember(CopyNode(recv), "y"),
                     VarargAt(0)};
    return MakeFuncCall(MakeVarRef("v_add"), args, 3);
}

[[cccc::comptime(attribute("vhooks"))]] void
register_v_hooks(AttrTarget *target, ...) {
    Type *ty = AttrTargetType(target);
    RegisterMemberHook(ty, "sum", __cccc_reflect(sum_hook));
    RegisterMemberHook(ty, "add", __cccc_reflect(add_hook));
}

[[cccc::test(return = 42)]]
int test_hook_result_is_typed_in_context(void) {
    struct V v = {20, 1};
    return (int)(v.sum() * 2.0f);
}

[[cccc::test(return = 42)]]
int test_hook_through_pointer(void) {
    struct V  v = {20, 1};
    struct V *p = &v;
    return (int)(p->sum() * 2.0f);
}

[[cccc::test(return = 42)]]
int test_hook_on_const_receiver(void) {
    const struct V v = {20, 1};
    return (int)(v.sum() * 2.0f);
}

[[cccc::test(return = 42)]]
int test_hook_arguments_reach_the_hook(void) {
    struct V v = {1, 1};
    return (int)v.add(40);
}

[[cccc::test(return = 42)]]
int test_hook_result_feeds_a_member_access_chain(void) {
    struct V a = {20, 1};
    struct V b = {a.sum(), 0};
    return (int)(b.sum() * 2.0f);
}
